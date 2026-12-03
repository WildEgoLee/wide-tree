#include "filesystem.hpp"
#include "tree_model.hpp"

#include <QApplication>
#include <QHeaderView>
#include <QTableView>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

#ifdef __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace files = widetree::filesystem;
using widetree::NodeId;
using Clock = std::chrono::steady_clock;

namespace {

class NativeModel final : public QAbstractItemModel {
 public:
  QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override {
    if (column != 0 || row < 0 || row >= rowCount(parent)) {
      return {};
    }
    const auto node = parent.isValid() ? id(parent) : tree_->root();
    return createIndex(row, 0, static_cast<quintptr>(tree_->child(node, row)));
  }
  QModelIndex parent(const QModelIndex& child) const override {
    if (!child.isValid()) {
      return {};
    }
    const auto parent = tree_->topology(id(child)).parent;
    return parent == tree_->root() ? QModelIndex{} : byId(parent);
  }
  int rowCount(const QModelIndex& parent = {}) const override {
    return tree_ ? static_cast<int>(tree_->topology(parent.isValid() ? id(parent) : tree_->root()).childCount) : 0;
  }
  int columnCount(const QModelIndex& = {}) const override { return 1; }
  QVariant data(const QModelIndex& index, int role) const override {
    if (!index.isValid() || role != Qt::DisplayRole) {
      return {};
    }
    const auto label = tree_->label(id(index));
    return QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
  }
  void replace(std::shared_ptr<const widetree::TreeSnapshot> next) {
    beginResetModel();
    tree_ = std::move(next);
    endResetModel();
  }
  QModelIndex byId(NodeId node) const {
    return createIndex(static_cast<int>(tree_->topology(node).rowInParent), 0, static_cast<quintptr>(node));
  }

 private:
  static NodeId id(const QModelIndex& index) { return static_cast<NodeId>(index.internalId()); }
  std::shared_ptr<const widetree::TreeSnapshot> tree_;
};

void require(bool good, const char* problem) {
  if (!good) {
    throw std::runtime_error(problem);
  }
}

double milliseconds(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

long residentKiB() {
#ifdef __linux__
  std::ifstream stat("/proc/self/statm");
  long pages = 0;
  long resident = 0;
  if (stat >> pages >> resident) {
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
  }
#endif
  return -1;
}

long peakKiB() {
#ifdef __linux__
  struct rusage usage {};
  if (getrusage(RUSAGE_SELF, &usage) == 0) {
    return usage.ru_maxrss;
  }
#endif
  return -1;
}

class FixedNativeDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;
  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    QSize result = QStyledItemDelegate::sizeHint(option, index);
    result.setHeight(22);
    return result;
  }
};

void settle(QAbstractItemView& view) {
  QApplication::processEvents();
  view.viewport()->repaint();
  QApplication::processEvents();
}

void select(QAbstractItemView& view, const QModelIndex& index) {
  require(index.isValid(), "missing selection");
  view.selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
  view.scrollTo(index, QAbstractItemView::PositionAtCenter);
  settle(view);
}

template<class Operation>
void measure(const char* name, int repeats, Operation operation) {
  std::vector<double> times;
  for (int i = 0; i < repeats; ++i) {
    const auto start = Clock::now();
    operation();
    times.push_back(milliseconds(start));
  }
  std::sort(times.begin(), times.end());
  std::cout << name << '\t' << times[times.size() / 2] << '\t'
            << times[(times.size() * 95 - 1) / 100] << '\t' << repeats << '\n';
}

}  // namespace

int main(int argc, char** argv) try {
  QApplication app(argc, argv);
  if (argc != 3) {
    std::cerr << "usage: widetree_qt_bench DIRECTORY wide|native\n";
    return 2;
  }
  const std::string_view engine = argv[2];
  require(engine == "wide" || engine == "native", "unknown engine");
  const bool wide = engine == "wide";
  const auto root = std::filesystem::path(app.arguments()[1].toStdU16String());

  const auto scanStart = Clock::now();
  auto snapshot = files::FileSnapshot::scan(root);
  std::cout << "# engine=" << engine << " nodes=" << snapshot->tree()->nodeCount()
            << " platform=" << QApplication::platformName().toStdString()
            << " scan_and_build_ms=" << milliseconds(scanStart)
            << " snapshot_rss_kib=" << residentKiB() << '\n';

  NativeModel nativeModel;
  widetree::qt::TreeModel flatModel;
  QTreeView nativeWidget;
  QTableView flatWidget;
  nativeWidget.setModel(&nativeModel);
  nativeWidget.setUniformRowHeights(true);
  nativeWidget.setItemDelegate(new FixedNativeDelegate(&nativeWidget));
  nativeWidget.setHeaderHidden(true);
  nativeWidget.setAnimated(false);
  nativeWidget.header()->setStretchLastSection(true);
  flatWidget.setModel(&flatModel);
  flatWidget.setItemDelegate(new widetree::qt::TreeDelegate(&flatWidget));
  flatWidget.verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  flatWidget.verticalHeader()->setDefaultSectionSize(22);
  flatWidget.verticalHeader()->hide();
  flatWidget.horizontalHeader()->hide();
  flatWidget.horizontalHeader()->setStretchLastSection(true);
  flatWidget.setShowGrid(false);
  QAbstractItemView& view = wide ? static_cast<QAbstractItemView&>(flatWidget)
                                 : static_cast<QAbstractItemView&>(nativeWidget);
  view.setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
  view.setSelectionMode(QAbstractItemView::SingleSelection);
  view.setEditTriggers(QAbstractItemView::NoEditTriggers);
  view.resize(850, 620);
  view.show();
  auto replace = [&](const files::ViewState& state) {
    if (wide) {
      require(flatModel.replace(files::restore(*snapshot, state, widetree::ViewConfig{true})), "wide replace");
      if (const auto row = files::selectedRow(*snapshot, flatModel.projection(), state)) {
        select(view, flatModel.index(static_cast<int>(*row), 0));
        return;
      }
    } else {
      nativeModel.replace(snapshot->tree());
      for (const auto& identity : state.expanded) {
        if (const auto id = snapshot->nodeOf(identity)) {
          nativeWidget.expand(nativeModel.byId(*id));
        }
      }
      if (state.selected) {
        if (const auto id = snapshot->nodeOf(*state.selected)) {
          select(view, nativeModel.byId(*id));
          return;
        }
      }
    }
    settle(view);
  };
  auto find = [&](const char* name) -> NodeId {
    const auto id = snapshot->findName(name);
    require(id.has_value(), name);
    return *id;
  };
  auto index = [&](NodeId node) {
    if (!wide) {
      return nativeModel.byId(node);
    }
    const auto row = flatModel.projection().rowOf(node);
    require(row.has_value(), "wide visible row");
    return flatModel.index(static_cast<int>(*row), 0);
  };
  auto toggle = [&](NodeId node, bool open) {
    const auto target = index(node);
    if (wide) {
      require(flatModel.toggle(target), "wide toggle");
      require(flatModel.projection().isExpanded(node) == open, "wide expansion state");
    } else {
      nativeWidget.setExpanded(target, open);
      require(nativeWidget.isExpanded(target) == open, "native expansion state");
    }
    settle(view);
  };
  auto search = [&] {
    const auto wanted = find("target-needle");
    QModelIndex target;
    if (wide) {
      const auto row = flatModel.reveal(wanted);
      require(row.has_value(), "wide search");
      target = flatModel.index(*row, 0);
    } else {
      target = nativeModel.byId(wanted);
      nativeWidget.expand(target.parent());
    }
    select(view, target);
    require(view.currentIndex().data().toString() == QStringLiteral("target-needle"), "search lands on target");
  };

  std::cout << "# operation\tp50_ms\tp95_ms\trepeats\n";
  files::ViewState initialState;
  for (NodeId node = 0; node < snapshot->tree()->nodeCount(); ++node) {
    if (snapshot->tree()->label(node).starts_with("split-")) {
      initialState.expanded.push_back(snapshot->identity(node));
    }
  }
  std::cout << "# initial_expanded_groups=" << initialState.expanded.size() << '\n';
  measure("attach_and_render", 1, [&] { replace(initialState); });
  if (wide) {
    std::cout << "# initial_segments=" << flatModel.projection().memory().segmentCount << '\n';
  }
  const auto head = find("a-group");
  const auto tail = find("z-group");
  toggle(head, true);
  toggle(head, false);
  measure("expand_collapse_head", 21, [&] { toggle(head, true); toggle(head, false); });
  measure("expand_collapse_tail", 21, [&] { toggle(tail, true); toggle(tail, false); });
  measure("search_scroll_and_reset", 21, [&] { search(); toggle(tail, false); });
  toggle(head, true);
  search();
  std::cout << "# expanded_rss_kib=" << residentKiB() << " peak_rss_kib=" << peakKiB() << '\n';
  const auto captureStart = Clock::now();
  const auto selected = find("target-needle");
  files::ViewState state;
  if (wide) {
    state = files::capture(*snapshot, flatModel.projection(), selected);
  } else {
    state.selected = snapshot->identity(selected);
    for (NodeId node = 1; node < snapshot->tree()->nodeCount(); ++node) {
      if (snapshot->tree()->topology(node).childCount != 0 &&
          nativeWidget.isExpanded(nativeModel.byId(node))) {
        state.expanded.push_back(snapshot->identity(node));
      }
    }
  }
  std::cout << "# capture_state_ms=" << milliseconds(captureStart) << '\n';
  const auto refreshStart = Clock::now();
  snapshot = files::FileSnapshot::scan(root);
  std::cout << "# refresh_scan_and_build_ms=" << milliseconds(refreshStart) << '\n';
  measure("replace_restore_and_render", 1, [&] { replace(state); });
  require(view.currentIndex().data().toString() == QStringLiteral("target-needle"),
          "replacement restores selection");
  require(state.expanded.size() == initialState.expanded.size() + 2, "captured expansion state");
  for (const auto& identity : state.expanded) {
    const auto id = snapshot->nodeOf(identity);
    require(id.has_value() &&
                (wide ? flatModel.projection().isExpanded(*id)
                      : nativeWidget.isExpanded(nativeModel.byId(*id))),
            "replacement restores expansion");
  }
  std::cout << "# final_peak_rss_kib=" << peakKiB() << '\n';
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
