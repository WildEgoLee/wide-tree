#include "widetree/view.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace widetree {
namespace {

ViewResult errorResult(Status status, std::uint64_t revision, RowCount rows) {
  ViewResult result;
  result.status = status;
  result.change.oldRevision = revision;
  result.change.newRevision = revision;
  result.change.oldRowCount = rows;
  result.change.newRowCount = rows;
  result.change.kind = ChangeKind::NoChange;
  return result;
}

}  // namespace

// `delta` is +1 or -1. Later spans sit strictly after the edited ordinal, so
// subtracting one never underflows a real begin.
void TreeView::shiftBegins(std::vector<ParentSpan>& parents, std::uint32_t from, int delta) {
  for (std::uint32_t i = from; i < parents.size(); ++i) {
    parents[i].begin = static_cast<std::uint32_t>(parents[i].begin + delta);
  }
}

void TreeView::rehash(IndexData& data) {
  const std::size_t n = data.parents.size();
  if (n == 0) {
    data.hashKeys.clear();
    data.hashVals.clear();
    return;
  }
  std::size_t cap = 1;
  const std::size_t need = n * 2;
  while (cap < need) {
    cap <<= 1;
  }
  data.hashKeys.assign(cap, kInvalidNode);
  data.hashVals.assign(cap, 0);
  const std::size_t mask = cap - 1;
  for (std::uint32_t i = 0; i < n; ++i) {
    std::size_t slot =
        static_cast<std::size_t>(static_cast<std::uint64_t>(data.parents[i].parent) * 0x9E3779B1ull) &
        mask;
    while (data.hashKeys[slot] != kInvalidNode) {
      slot = (slot + 1) & mask;
    }
    data.hashKeys[slot] = data.parents[i].parent;
    data.hashVals[slot] = i;
  }
}

TreeView::IndexData& TreeView::writeIndex(ExpandIndex& index) {
  // use_count is exact on this thread. A candidate that has not edited a
  // parent still shares the live payload; the first edit unshares it.
  if (!index.data || index.data.use_count() != 1) {
    index.data = std::make_shared<IndexData>(index.data ? *index.data : IndexData{});
  }
  return *index.data;
}

const TreeView::IndexData& TreeView::readIndex(const ExpandIndex& index) {
  static const IndexData kEmpty;
  return index.data ? *index.data : kEmpty;
}

void TreeView::ExpandBitmap::reset(std::uint32_t nodeCount) {
  words_.assign((static_cast<std::size_t>(nodeCount) + 63u) / 64u, 0);
  count_ = 0;
}

bool TreeView::ExpandBitmap::test(std::uint32_t i) const noexcept {
  return ((words_[i >> 6] >> (i & 63u)) & 1ull) != 0;
}

void TreeView::ExpandBitmap::set(std::uint32_t i) noexcept {
  const std::uint64_t mask = 1ull << (i & 63u);
  std::uint64_t& word = words_[i >> 6];
  if ((word & mask) == 0) {
    word |= mask;
    ++count_;
  }
}

void TreeView::ExpandBitmap::clear(std::uint32_t i) noexcept {
  const std::uint64_t mask = 1ull << (i & 63u);
  std::uint64_t& word = words_[i >> 6];
  if ((word & mask) != 0) {
    word &= ~mask;
    --count_;
  }
}

ViewResult TreeView::reset(std::shared_ptr<const TreeSnapshot> snapshot, ViewConfig config) {
  if (!snapshot) {
    return errorResult(Status::NoSnapshot, revision_, rowCount_);
  }
  const std::uint64_t oldRevision = revision_;
  const RowCount oldCount = rowCount_;

  ExpandBitmap bits;
  bits.reset(snapshot->nodeCount());
  ExpandIndex index;
  TreeView scratch;
  scratch.snap_ = snapshot;
  scratch.hideRoot_ = config.hideRoot;
  std::vector<Segment> segments;
  scratch.project(bits, index, segments);
  std::vector<RowIndex> prefix;
  RowCount rows = 0;
  buildPrefix(segments, prefix, rows);

  snap_ = std::move(snapshot);
  hideRoot_ = config.hideRoot;
  bits_ = std::move(bits);
  index_ = std::move(index);
  segments_ = std::move(segments);
  prefix_ = std::move(prefix);
  rowCount_ = rows;
  ++revision_;

  ViewResult result;
  result.status = Status::Ok;
  result.change.oldRevision = oldRevision;
  result.change.newRevision = revision_;
  result.change.oldRowCount = oldCount;
  result.change.newRowCount = rowCount_;
  result.change.kind = ChangeKind::Reset;
  result.change.splice = RowSplice{0, oldCount, rowCount_};
  return result;
}

bool TreeView::isExpanded(NodeId id) const noexcept {
  if (!snap_ || !snap_->contains(id)) {
    return false;
  }
  return bits_.test(id);
}

bool TreeView::isVisible(NodeId id) const {
  if (!snap_ || !snap_->contains(id)) {
    return false;
  }
  const NodeId root = snap_->root();
  if (id == root) {
    return !hideRoot_;
  }
  const std::uint32_t guard = snap_->nodeCount() + 1u;
  NodeId cur = id;
  for (std::uint32_t steps = 0; steps < guard; ++steps) {
    const NodeId parent = snap_->topology(cur).parent;
    if (parent == kInvalidNode || !snap_->contains(parent)) {
      return false;
    }
    if (hideRoot_ && parent == root) {
      return true;
    }
    if (!bits_.test(parent)) {
      return false;
    }
    if (parent == root) {
      return true;
    }
    cur = parent;
  }
  return false;
}

std::optional<RowIndex> TreeView::rowOf(NodeId id) const {
  if (!snap_ || !snap_->contains(id)) {
    return std::nullopt;
  }
  if (const auto location = findVisibleSegment(id)) {
    return prefix_[location->index] + (location->ordinal - segments_[location->index].begin);
  }
  return std::nullopt;
}

std::optional<TreeView::SegmentLocation> TreeView::findVisibleSegment(NodeId id) const {
  const NodeId root = snap_->root();
  if (hideRoot_ && id == root) {
    return std::nullopt;
  }
  const NodeTopology& topology = snap_->topology(id);
  const NodeId segmentParent =
      id == root || (hideRoot_ && topology.parent == root) ? kDisplayRoot : topology.parent;
  const std::uint32_t ordinal = topology.rowInParent;
  const auto matches = [segmentParent, ordinal](const Segment& segment) {
    return segment.parent == segmentParent && ordinal >= segment.begin && ordinal < segment.end;
  };
  const auto first = segments_.begin();
  const auto last = segments_.end();
  if (segments_.size() <= 8) {
    const auto found = std::find_if(first, last, matches);
    if (found != last) {
      return SegmentLocation{static_cast<std::size_t>(found - first), ordinal};
    }
    return std::nullopt;
  }
  // Visible rows are a subsequence of preorder. Check membership because the
  // predecessor segment may skip hidden descendants inside its rank range.
  const auto after = std::upper_bound(
      first, last, snap_->preorder_[id], [this](std::uint32_t rank, const Segment& segment) {
        return rank < snap_->preorder_[childAt(segment.parent, segment.begin)];
      });
  if (after != first) {
    const auto found = after - 1;
    if (matches(*found)) {
      return SegmentLocation{static_cast<std::size_t>(found - first), ordinal};
    }
  }
  return std::nullopt;
}

std::size_t TreeView::getVisibleRows(RowIndex start, std::span<VisibleRow> out) const {
  if (!snap_ || out.empty() || start >= rowCount_) {
    return 0;
  }
  std::size_t segmentIndex = 0;
  std::uint32_t ordinal = 0;
  if (!locate(start, segmentIndex, ordinal)) {
    return 0;
  }
  std::size_t written = 0;
  RowIndex row = start;
  while (written < out.size() && segmentIndex < segments_.size()) {
    const Segment& segment = segments_[segmentIndex];
    while (ordinal < segment.end && written < out.size()) {
      const NodeId id = childAt(segment.parent, ordinal);
      const NodeTopology& topo = snap_->topology(id);
      VisibleRow& dst = out[written];
      dst.row = row;
      dst.id = id;
      dst.depth = segment.depth;
      dst.ordinalInParent = ordinal;
      dst.childCount = topo.childCount;
      dst.expanded = bits_.test(id);
      dst.label = snap_->label(id);
      dst.payload = snap_->payload(id);
      ++written;
      ++row;
      ++ordinal;
    }
    ++segmentIndex;
    if (segmentIndex < segments_.size()) {
      ordinal = segments_[segmentIndex].begin;
    }
  }
  return written;
}

std::optional<RowRef> TreeView::rowRef(RowIndex row) const {
  if (!snap_ || row >= rowCount_) {
    return std::nullopt;
  }
  std::size_t segmentIndex = 0;
  std::uint32_t ordinal = 0;
  if (!locate(row, segmentIndex, ordinal)) {
    return std::nullopt;
  }
  RowRef ref;
  ref.snapshotId = snap_->id();
  ref.revision = revision_;
  ref.row = row;
  ref.node = childAt(segments_[segmentIndex].parent, ordinal);
  return ref;
}

ViewResult TreeView::expandAt(RowRef ref) {
  NodeId id = kInvalidNode;
  if (const Status status = checkRef(ref, id); status != Status::Ok) {
    return errorResult(status, revision_, rowCount_);
  }
  if (snap_->topology(id).childCount == 0 || bits_.test(id)) {
    return noChange();
  }

  const std::uint64_t oldRevision = revision_;
  const RowCount oldCount = rowCount_;
  ExpandBitmap bits = bits_;
  ExpandIndex index = index_;
  bits.set(id);
  const NodeId parent = snap_->topology(id).parent;
  if (parent != kInvalidNode) {
    insertOrdinal(index, parent, snap_->topology(id).rowInParent);
  }
  std::size_t segIndex = 0;
  std::uint32_t ordinal = 0;
  if (!locate(ref.row, segIndex, ordinal)) {
    return errorResult(Status::InvalidRowRef, oldRevision, oldCount);
  }
  spliceExpand(id, segIndex, ordinal, bits, index);
  bits_ = std::move(bits);
  index_ = std::move(index);
  ++revision_;
  const RowCount inserted = rowCount_ - oldCount;
  return finishSplice(oldRevision, oldCount, ref.row + 1, 0, inserted, ref.row);
}

ViewResult TreeView::collapseAt(RowRef ref) {
  NodeId id = kInvalidNode;
  if (const Status status = checkRef(ref, id); status != Status::Ok) {
    return errorResult(status, revision_, rowCount_);
  }
  if (!bits_.test(id)) {
    return noChange();
  }

  const std::uint64_t oldRevision = revision_;
  const RowCount oldCount = rowCount_;
  ExpandBitmap bits = bits_;
  ExpandIndex index = index_;
  bits.clear(id);
  const NodeId parent = snap_->topology(id).parent;
  if (parent != kInvalidNode) {
    eraseOrdinal(index, parent, snap_->topology(id).rowInParent);
  }
  std::size_t segIndex = 0;
  std::uint32_t ordinal = 0;
  if (!locate(ref.row, segIndex, ordinal)) {
    return errorResult(Status::InvalidRowRef, oldRevision, oldCount);
  }
  (void)ordinal;
  spliceCollapse(segIndex);
  bits_ = std::move(bits);
  index_ = std::move(index);
  ++revision_;
  const RowCount removed = oldCount - rowCount_;
  return finishSplice(oldRevision, oldCount, ref.row + 1, removed, 0, ref.row);
}

ViewResult TreeView::reveal(NodeId id) {
  if (!snap_) {
    return errorResult(Status::NoSnapshot, revision_, rowCount_);
  }
  if (!snap_->contains(id) || (hideRoot_ && id == snap_->root())) {
    return errorResult(Status::InvalidNode, revision_, rowCount_);
  }
  if (isVisible(id)) {
    return noChange();
  }

  // Nearest collapsed ancestor first. The back() entry is the outermost one,
  // which is the only toggled node already on screen.
  std::vector<NodeId> toExpand;
  NodeId cur = id;
  const NodeId root = snap_->root();
  const std::uint32_t guard = snap_->nodeCount() + 1u;
  for (std::uint32_t steps = 0; steps < guard; ++steps) {
    const NodeId parent = snap_->topology(cur).parent;
    if (parent == kInvalidNode || !snap_->contains(parent)) {
      break;
    }
    if (hideRoot_ && parent == root) {
      break;
    }
    if (!bits_.test(parent)) {
      toExpand.push_back(parent);
    }
    if (parent == root) {
      break;
    }
    cur = parent;
  }
  if (toExpand.empty()) {
    return noChange();
  }

  const NodeId anchor = toExpand.back();
  const auto location = findVisibleSegment(anchor);
  if (!location) {
    return errorResult(Status::InvalidNode, revision_, rowCount_);
  }
  const auto [segIndex, ordinal] = *location;
  const RowIndex anchorRow = prefix_[segIndex] + (ordinal - segments_[segIndex].begin);

  const std::uint64_t oldRevision = revision_;
  const RowCount oldCount = rowCount_;
  ExpandBitmap bits = bits_;
  std::vector<OrdinalInsert> inserts;
  inserts.reserve(toExpand.size());
  for (NodeId node : toExpand) {
    bits.set(node);
    const NodeId parent = snap_->topology(node).parent;
    if (parent != kInvalidNode) {
      inserts.push_back(OrdinalInsert{parent, snap_->topology(node).rowInParent});
    }
  }
  ExpandIndex index = mergeInserts(index_, inserts);
  // The anchor is the only toggled node already on screen. Inner ancestors are
  // expanded in this bits/index, so one subtree emission is the final shape.
  spliceExpand(anchor, segIndex, ordinal, bits, index);
  bits_ = std::move(bits);
  index_ = std::move(index);
  ++revision_;
  const RowCount inserted = rowCount_ - oldCount;
  return finishSplice(oldRevision, oldCount, anchorRow + 1, 0, inserted, anchorRow);
}

std::vector<SegmentInfo> TreeView::segments() const {
  std::vector<SegmentInfo> out;
  out.reserve(segments_.size());
  for (std::size_t i = 0; i < segments_.size(); ++i) {
    const Segment& segment = segments_[i];
    out.push_back(SegmentInfo{segment.parent, segment.begin, segment.end, segment.depth,
                              prefix_[i]});
  }
  return out;
}

MemoryReport TreeView::memory() const {
  MemoryReport report;
  if (snap_) {
    report.snapshotBytes = snap_->residentBytes();
  }
  report.bitmapBytes = bits_.bytes();
  report.segmentCount = static_cast<std::uint32_t>(segments_.size());
  report.segmentBytes = segments_.size() * sizeof(Segment);
  report.prefixBytes = prefix_.size() * sizeof(RowIndex);
  const IndexData& stored = readIndex(index_);
  report.indexedParentCount = static_cast<std::uint32_t>(stored.parents.size());
  report.expandedCount = bits_.count();
  report.indexPayloadBytes = stored.ordinals.size() * sizeof(std::uint32_t);
  // Span table, spare ordinal capacity, and the open-addressed parent lookup.
  report.indexNodeEstimateBytes =
      stored.parents.capacity() * sizeof(ParentSpan) +
      (stored.ordinals.capacity() - stored.ordinals.size()) * sizeof(std::uint32_t) +
      stored.hashKeys.capacity() * sizeof(NodeId) +
      stored.hashVals.capacity() * sizeof(std::uint32_t);
  return report;
}

const char* TreeView::checkInvariants() const {
  if (!snap_) {
    return segments_.empty() && rowCount_ == 0 ? nullptr : "projection without snapshot";
  }
  if (prefix_.size() != segments_.size() + 1) {
    return "prefix length";
  }
  if (prefix_.empty() || prefix_[0] != 0 || prefix_.back() != rowCount_) {
    return "prefix bounds";
  }
  RowIndex expect = 0;
  for (std::size_t i = 0; i < segments_.size(); ++i) {
    const Segment& segment = segments_[i];
    if (segment.end <= segment.begin) {
      return "empty segment";
    }
    if (prefix_[i] != expect) {
      return "prefix mismatch";
    }
    const RowCount len = static_cast<RowCount>(segment.end - segment.begin);
    expect += len;
    if (i > 0) {
      const Segment& prev = segments_[i - 1];
      if (prev.parent == segment.parent && prev.depth == segment.depth &&
          prev.end == segment.begin) {
        return "adjacent segments can merge";
      }
    }
    if (segment.parent == kDisplayRoot) {
      if (segment.depth != 0) {
        return "display segment depth";
      }
      const std::uint32_t limit =
          hideRoot_ ? snap_->topology(snap_->root()).childCount : 1u;
      if (segment.end > limit) {
        return "display segment range";
      }
    } else {
      if (!snap_->contains(segment.parent)) {
        return "segment parent";
      }
      if (!bits_.test(segment.parent)) {
        return "segment parent is not expanded";
      }
      if (segment.end > snap_->topology(segment.parent).childCount) {
        return "segment range";
      }
      if (segment.depth != depthOf(segment.parent) + 1u) {
        return "segment depth";
      }
    }
  }
  if (expect != rowCount_) {
    return "row count";
  }

  const IndexData& index = readIndex(index_);
  std::uint32_t cursor = 0;
  NodeId previousParent = 0;
  bool seenParent = false;
  for (const ParentSpan& span : index.parents) {
    if (span.count == 0) {
      return "empty index entry";
    }
    if (!snap_->contains(span.parent)) {
      return "index parent";
    }
    if (seenParent && span.parent <= previousParent) {
      return "index parent order";
    }
    if (span.begin != cursor) {
      return "index span gap";
    }
    const std::uint64_t end =
        static_cast<std::uint64_t>(span.begin) + static_cast<std::uint64_t>(span.count);
    if (end > index.ordinals.size()) {
      return "index span range";
    }
    for (std::uint32_t i = 0; i < span.count; ++i) {
      const std::uint32_t ordinal = index.ordinals[span.begin + i];
      if (i > 0 && ordinal <= index.ordinals[span.begin + i - 1]) {
        return "index order";
      }
      if (ordinal >= snap_->topology(span.parent).childCount) {
        return "index ordinal";
      }
      const NodeId child = snap_->child(span.parent, ordinal);
      if (!bits_.test(child)) {
        return "index child is not expanded";
      }
    }
    cursor = static_cast<std::uint32_t>(end);
    previousParent = span.parent;
    seenParent = true;
  }
  if (cursor != index.ordinals.size()) {
    return "index span end";
  }
  if (index.parents.empty()) {
    if (!index.hashKeys.empty() || !index.hashVals.empty()) {
      return "index hash";
    }
  } else {
    if (index.hashKeys.size() != index.hashVals.size() || index.hashKeys.empty() ||
        (index.hashKeys.size() & (index.hashKeys.size() - 1)) != 0 ||
        index.hashKeys.size() < index.parents.size() * 2) {
      return "index hash";
    }
    for (std::uint32_t i = 0; i < index.parents.size(); ++i) {
      const ParentSpan* found = findSpan(index_, index.parents[i].parent);
      if (found != &index.parents[i]) {
        return "index hash";
      }
    }
  }

  for (std::uint32_t id = 0; id < snap_->nodeCount(); ++id) {
    if (!bits_.test(id)) {
      continue;
    }
    const NodeId parent = snap_->topology(id).parent;
    if (parent == kInvalidNode) {
      continue;
    }
    const ParentSpan* span = findSpan(index_, parent);
    if (span == nullptr) {
      return "expanded node missing from index";
    }
    const auto begin = index.ordinals.begin() + span->begin;
    const auto end = begin + span->count;
    const std::uint32_t ordinal = snap_->topology(id).rowInParent;
    if (!std::binary_search(begin, end, ordinal)) {
      return "expanded ordinal missing from index";
    }
  }
  return nullptr;
}

Status TreeView::checkRef(RowRef ref, NodeId& outId) const {
  if (!snap_) {
    return Status::NoSnapshot;
  }
  if (ref.snapshotId != snap_->id()) {
    return Status::StaleSnapshot;
  }
  if (ref.revision != revision_) {
    return Status::StaleRowRef;
  }
  if (ref.row >= rowCount_) {
    return Status::InvalidRowRef;
  }
  std::size_t segmentIndex = 0;
  std::uint32_t ordinal = 0;
  if (!locate(ref.row, segmentIndex, ordinal)) {
    return Status::InvalidRowRef;
  }
  const NodeId id = childAt(segments_[segmentIndex].parent, ordinal);
  if (id != ref.node) {
    return Status::InvalidRowRef;
  }
  outId = id;
  return Status::Ok;
}

NodeId TreeView::childAt(NodeId segmentParent, std::uint32_t ordinal) const {
  if (segmentParent == kDisplayRoot) {
    if (!hideRoot_) {
      return snap_->root();
    }
    return snap_->child(snap_->root(), ordinal);
  }
  return snap_->child(segmentParent, ordinal);
}

bool TreeView::locate(RowIndex row, std::size_t& segmentIndex,
                      std::uint32_t& ordinal) const {
  if (row >= rowCount_ || segments_.empty()) {
    return false;
  }
  std::size_t lo = 0;
  std::size_t hi = segments_.size();
  while (lo + 1 < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (prefix_[mid] <= row) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  const Segment& segment = segments_[lo];
  const RowIndex delta = row - prefix_[lo];
  if (delta >= static_cast<RowIndex>(segment.end - segment.begin)) {
    return false;
  }
  segmentIndex = lo;
  ordinal = segment.begin + static_cast<std::uint32_t>(delta);
  return true;
}

void TreeView::project(const ExpandBitmap& bits, const ExpandIndex& index,
                       std::vector<Segment>& out) const {
  out.clear();
  if (!snap_) {
    return;
  }
  const NodeId root = snap_->root();
  std::uint32_t rootOrdinalStorage = 0;

  Frame top{};
  top.segmentParent = kDisplayRoot;
  top.depth = 0;
  if (!hideRoot_) {
    top.childCount = 1;
    if (bits.test(root)) {
      top.ords = &rootOrdinalStorage;
      top.ordCount = 1;
    }
  } else {
    top.childCount = snap_->topology(root).childCount;
    std::uint32_t count = 0;
    top.ords = ordinalsOf(index, root, count);
    top.ordCount = count;
  }
  emitExpanded(bits, index, top, out);
}

void TreeView::emitExpanded(const ExpandBitmap& bits, const ExpandIndex& index, Frame top,
                            std::vector<Segment>& out) const {
  std::vector<Frame> stack;
  stack.reserve(64);
  stack.push_back(top);

  while (!stack.empty()) {
    const Frame cur = stack.back();
    if (cur.nextExp >= cur.ordCount) {
      if (cur.begin < cur.childCount) {
        out.push_back(Segment{cur.segmentParent, cur.begin, cur.childCount, cur.depth});
      }
      stack.pop_back();
      continue;
    }

    const std::uint32_t ordinal = cur.ords[cur.nextExp];
    stack.back().nextExp = cur.nextExp + 1;
    if (ordinal < cur.begin || ordinal >= cur.childCount) {
      continue;
    }
    const std::uint32_t end = ordinal + 1;
    if (cur.begin < end) {
      out.push_back(Segment{cur.segmentParent, cur.begin, end, cur.depth});
    }
    stack.back().begin = end;

    const NodeId child = childAt(cur.segmentParent, ordinal);
    if (child == kInvalidNode || !snap_->contains(child)) {
      continue;
    }
    const std::uint32_t kids = snap_->topology(child).childCount;
    if (!bits.test(child) || kids == 0) {
      continue;
    }
    Frame childFrame{};
    childFrame.segmentParent = child;
    childFrame.depth = cur.depth + 1;
    childFrame.childCount = kids;
    std::uint32_t count = 0;
    childFrame.ords = ordinalsOf(index, child, count);
    childFrame.ordCount = count;
    stack.push_back(childFrame);
  }
}

void TreeView::rebuildPrefixFrom(std::size_t seg) {
  prefix_.resize(segments_.size() + 1);
  RowIndex row = 0;
  if (seg > 0) {
    row = prefix_[seg];
  } else {
    prefix_[0] = 0;
  }
  if (seg > segments_.size()) {
    seg = segments_.size();
  }
  for (std::size_t i = seg; i < segments_.size(); ++i) {
    prefix_[i] = row;
    row += static_cast<RowCount>(segments_[i].end) - static_cast<RowCount>(segments_[i].begin);
  }
  prefix_[segments_.size()] = row;
  rowCount_ = row;
}

void TreeView::spliceExpand(NodeId id, std::size_t segIndex, std::uint32_t ordinal,
                            const ExpandBitmap& bits, const ExpandIndex& index) {
  const Segment hostBefore = segments_[segIndex];
  Segment host = hostBefore;
  host.end = ordinal + 1;
  segments_[segIndex] = host;

  Frame top{};
  top.segmentParent = id;
  top.depth = hostBefore.depth + 1;
  top.childCount = snap_->topology(id).childCount;
  std::uint32_t count = 0;
  top.ords = ordinalsOf(index, id, count);
  top.ordCount = count;

  std::vector<Segment> extra;
  emitExpanded(bits, index, top, extra);
  const bool hasRight = ordinal + 1 < hostBefore.end;
  if (hasRight) {
    extra.push_back(Segment{hostBefore.parent, ordinal + 1, hostBefore.end, hostBefore.depth});
  }
  if (!extra.empty()) {
    segments_.insert(segments_.begin() + static_cast<std::ptrdiff_t>(segIndex + 1), extra.begin(),
                     extra.end());
  }
  rebuildPrefixFrom(segIndex);
}

void TreeView::spliceCollapse(std::size_t segIndex) {
  // The unhidden root is segment 0 by itself, so its descendants are the
  // whole suffix. Dropping that suffix is a size change, not a scan.
  if (segIndex == 0 && !hideRoot_) {
    segments_.resize(1);
    rebuildPrefixFrom(0);
    return;
  }
  Segment& cur = segments_[segIndex];
  const std::uint32_t depth = cur.depth;
  const std::size_t first = segIndex + 1;
  std::size_t end = first;
  while (end < segments_.size() && segments_[end].depth > depth) {
    ++end;
  }
  if (end < segments_.size()) {
    const Segment& next = segments_[end];
    if (cur.parent == next.parent && depth == next.depth && cur.end == next.begin) {
      // Erase the merged sibling with the descendants to move the suffix once.
      cur.end = next.end;
      ++end;
    }
  }
  if (first < end) {
    segments_.erase(segments_.begin() + static_cast<std::ptrdiff_t>(first),
                    segments_.begin() + static_cast<std::ptrdiff_t>(end));
  }
  rebuildPrefixFrom(segIndex);
}

void TreeView::buildPrefix(const std::vector<Segment>& segments,
                           std::vector<RowIndex>& prefix, RowCount& rowCount) {
  prefix.resize(segments.size() + 1);
  prefix[0] = 0;
  for (std::size_t i = 0; i < segments.size(); ++i) {
    const RowCount len =
        static_cast<RowCount>(segments[i].end) - static_cast<RowCount>(segments[i].begin);
    prefix[i + 1] = prefix[i] + len;
  }
  rowCount = prefix.back();
}

const TreeView::ParentSpan* TreeView::findSpan(const ExpandIndex& index, NodeId parent) {
  const IndexData& data = readIndex(index);
  if (data.parents.empty() || data.hashKeys.empty()) {
    return nullptr;
  }
  const std::size_t mask = data.hashKeys.size() - 1;
  std::size_t slot =
      static_cast<std::size_t>(static_cast<std::uint64_t>(parent) * 0x9E3779B1ull) & mask;
  while (true) {
    const NodeId key = data.hashKeys[slot];
    if (key == kInvalidNode) {
      return nullptr;
    }
    if (key == parent) {
      return &data.parents[data.hashVals[slot]];
    }
    slot = (slot + 1) & mask;
  }
}

const std::uint32_t* TreeView::ordinalsOf(const ExpandIndex& index, NodeId parent,
                                          std::uint32_t& count) {
  const ParentSpan* span = findSpan(index, parent);
  if (span == nullptr || span->count == 0) {
    count = 0;
    return nullptr;
  }
  count = span->count;
  return readIndex(index).ordinals.data() + span->begin;
}

void TreeView::insertOrdinal(ExpandIndex& index, NodeId parent, std::uint32_t ordinal) {
  IndexData& data = writeIndex(index);
  auto& parents = data.parents;
  auto& ordinals = data.ordinals;
  const auto it = std::lower_bound(
      parents.begin(), parents.end(), parent,
      [](const ParentSpan& span, NodeId id) { return span.parent < id; });
  if (it == parents.end() || it->parent != parent) {
    const std::uint32_t begin =
        it == parents.end() ? static_cast<std::uint32_t>(ordinals.size()) : it->begin;
    const std::uint32_t pos = static_cast<std::uint32_t>(it - parents.begin());
    ordinals.insert(ordinals.begin() + begin, ordinal);
    parents.insert(parents.begin() + pos, ParentSpan{parent, begin, 1});
    shiftBegins(parents, pos + 1, 1);
    rehash(data);
    return;
  }
  const std::uint32_t pos = static_cast<std::uint32_t>(it - parents.begin());
  const auto rangeBegin = ordinals.begin() + parents[pos].begin;
  const auto rangeEnd = rangeBegin + parents[pos].count;
  const auto found = std::lower_bound(rangeBegin, rangeEnd, ordinal);
  if (found != rangeEnd && *found == ordinal) {
    return;
  }
  const std::uint32_t at = static_cast<std::uint32_t>(found - ordinals.begin());
  ordinals.insert(ordinals.begin() + at, ordinal);
  parents[pos].count += 1;
  shiftBegins(parents, pos + 1, 1);
  rehash(data);
}

void TreeView::eraseOrdinal(ExpandIndex& index, NodeId parent, std::uint32_t ordinal) {
  IndexData& data = writeIndex(index);
  auto& parents = data.parents;
  auto& ordinals = data.ordinals;
  const auto it = std::lower_bound(
      parents.begin(), parents.end(), parent,
      [](const ParentSpan& span, NodeId id) { return span.parent < id; });
  if (it == parents.end() || it->parent != parent) {
    return;
  }
  const std::uint32_t pos = static_cast<std::uint32_t>(it - parents.begin());
  const auto rangeBegin = ordinals.begin() + parents[pos].begin;
  const auto rangeEnd = rangeBegin + parents[pos].count;
  const auto found = std::lower_bound(rangeBegin, rangeEnd, ordinal);
  if (found == rangeEnd || *found != ordinal) {
    return;
  }
  const std::uint32_t at = static_cast<std::uint32_t>(found - ordinals.begin());
  ordinals.erase(ordinals.begin() + at);
  if (parents[pos].count == 1) {
    parents.erase(parents.begin() + pos);
    shiftBegins(parents, pos, -1);
    rehash(data);
    return;
  }
  parents[pos].count -= 1;
  shiftBegins(parents, pos + 1, -1);
  rehash(data);
}

TreeView::ExpandIndex TreeView::mergeInserts(const ExpandIndex& index,
                                             std::span<const OrdinalInsert> inserts) {
  if (inserts.empty()) {
    return index;
  }
  const IndexData& src = readIndex(index);
  std::vector<OrdinalInsert> sorted(inserts.begin(), inserts.end());
  std::sort(sorted.begin(), sorted.end(), [](const OrdinalInsert& a, const OrdinalInsert& b) {
    if (a.parent != b.parent) {
      return a.parent < b.parent;
    }
    return a.ordinal < b.ordinal;
  });
  sorted.erase(std::unique(sorted.begin(), sorted.end(),
                           [](const OrdinalInsert& a, const OrdinalInsert& b) {
                             return a.parent == b.parent && a.ordinal == b.ordinal;
                           }),
               sorted.end());

  ExpandIndex out;
  IndexData& dst = writeIndex(out);
  dst.parents.reserve(src.parents.size() + sorted.size());
  dst.ordinals.reserve(src.ordinals.size() + sorted.size());
  std::size_t spanIndex = 0;
  std::size_t insertIndex = 0;
  while (spanIndex < src.parents.size() || insertIndex < sorted.size()) {
    const bool haveOld = spanIndex < src.parents.size();
    const bool haveNew = insertIndex < sorted.size();
    NodeId parent = kInvalidNode;
    if (haveOld && haveNew) {
      parent = std::min(src.parents[spanIndex].parent, sorted[insertIndex].parent);
    } else if (haveOld) {
      parent = src.parents[spanIndex].parent;
    } else {
      parent = sorted[insertIndex].parent;
    }

    const std::uint32_t begin = static_cast<std::uint32_t>(dst.ordinals.size());
    const std::uint32_t* oldOrds = nullptr;
    std::uint32_t oldCount = 0;
    std::uint32_t oldAt = 0;
    if (haveOld && src.parents[spanIndex].parent == parent) {
      const ParentSpan& old = src.parents[spanIndex++];
      oldOrds = src.ordinals.data() + old.begin;
      oldCount = old.count;
      if (!haveNew || sorted[insertIndex].parent != parent) {
        dst.ordinals.insert(dst.ordinals.end(), oldOrds, oldOrds + oldCount);
        dst.parents.push_back(ParentSpan{parent, begin, oldCount});
        continue;
      }
    }

    while (oldAt < oldCount ||
           (insertIndex < sorted.size() && sorted[insertIndex].parent == parent)) {
      const bool takeOld =
          oldAt < oldCount &&
          (insertIndex >= sorted.size() || sorted[insertIndex].parent != parent ||
           oldOrds[oldAt] <= sorted[insertIndex].ordinal);
      std::uint32_t value = 0;
      if (takeOld) {
        value = oldOrds[oldAt++];
        if (insertIndex < sorted.size() && sorted[insertIndex].parent == parent &&
            sorted[insertIndex].ordinal == value) {
          ++insertIndex;
        }
      } else {
        value = sorted[insertIndex++].ordinal;
      }
      if (dst.ordinals.size() == begin || dst.ordinals.back() != value) {
        dst.ordinals.push_back(value);
      }
    }
    const std::uint32_t count = static_cast<std::uint32_t>(dst.ordinals.size() - begin);
    if (count > 0) {
      dst.parents.push_back(ParentSpan{parent, begin, count});
    }
  }
  rehash(dst);
  return out;
}

TreeView::Candidate TreeView::candidateFrom(ExpandBitmap bits, ExpandIndex index) const {
  Candidate candidate;
  candidate.bits = std::move(bits);
  candidate.index = std::move(index);
  project(candidate.bits, candidate.index, candidate.segments);
  buildPrefix(candidate.segments, candidate.prefix, candidate.rowCount);
  return candidate;
}

void TreeView::commit(Candidate& candidate) {
  bits_ = std::move(candidate.bits);
  index_ = std::move(candidate.index);
  segments_ = std::move(candidate.segments);
  prefix_ = std::move(candidate.prefix);
  rowCount_ = candidate.rowCount;
  ++revision_;
}

ViewResult TreeView::finishSplice(std::uint64_t oldRevision, RowCount oldCount, RowIndex first,
                                  RowCount removed, RowCount inserted, RowIndex iconRow) {
  ViewResult result;
  result.status = Status::Ok;
  result.change.oldRevision = oldRevision;
  result.change.newRevision = revision_;
  result.change.oldRowCount = oldCount;
  result.change.newRowCount = rowCount_;
  result.change.kind = ChangeKind::Splice;
  result.change.splice = RowSplice{first, removed, inserted};
  result.change.iconRows.push_back(iconRow);
  return result;
}

ViewResult TreeView::noChange() const {
  ViewResult result;
  result.status = Status::NoChange;
  result.change.oldRevision = revision_;
  result.change.newRevision = revision_;
  result.change.oldRowCount = rowCount_;
  result.change.newRowCount = rowCount_;
  result.change.kind = ChangeKind::NoChange;
  return result;
}

std::uint32_t TreeView::depthOf(NodeId id) const {
  if (!hideRoot_ && id == snap_->root()) {
    return 0;
  }
  std::uint32_t depth = 0;
  NodeId cur = id;
  const NodeId root = snap_->root();
  const std::uint32_t guard = snap_->nodeCount() + 1u;
  for (std::uint32_t steps = 0; steps < guard; ++steps) {
    const NodeId parent = snap_->topology(cur).parent;
    if (parent == kInvalidNode) {
      break;
    }
    ++depth;
    if (hideRoot_ && parent == root) {
      // The real root is not a row, so a direct child is depth 0 and `depth`
      // was just incremented to 1. Undo that.
      return depth - 1u;
    }
    if (parent == root) {
      return depth;
    }
    cur = parent;
  }
  return depth;
}

}  // namespace widetree
