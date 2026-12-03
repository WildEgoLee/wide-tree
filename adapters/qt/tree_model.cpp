#include "tree_model.hpp"

#include <QApplication>
#include <QScopedValueRollback>
#include <QStyle>

#include <algorithm>
#include <limits>

namespace widetree::qt {
namespace {
constexpr auto kMaxRows = static_cast<RowCount>(std::numeric_limits<int>::max());
}

int TreeModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(view_.rowCount());
}

int TreeModel::columnCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : 1;
}

QVariant TreeModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0) {
    return {};
  }
  VisibleRow row;
  if (view_.getVisibleRows(static_cast<RowIndex>(index.row()), {&row, 1}) != 1) {
    return {};
  }
  switch (role) {
    case Qt::DisplayRole:
      return QString::fromUtf8(row.label.data(), static_cast<qsizetype>(row.label.size()));
    case DepthRole:
      return row.depth;
    case ExpandedRole:
      return row.expanded;
    case HasChildrenRole:
      return row.childCount != 0;
    case NodeIdRole:
      return row.id;
    default:
      return {};
  }
}

bool TreeModel::replace(TreeView view) {
  if (publishing_ || view.rowCount() > kMaxRows) {
    return false;
  }
  QScopedValueRollback guard(publishing_, true);
  beginResetModel();
  view_ = std::move(view);
  endResetModel();
  return true;
}

bool TreeModel::toggle(const QModelIndex& index) {
  if (publishing_ || index.model() != this || !index.isValid() || index.column() != 0) {
    return false;
  }
  const auto ref = view_.rowRef(static_cast<RowIndex>(index.row()));
  if (!ref || view_.snapshot()->topology(ref->node).childCount == 0) {
    return false;
  }
  TreeView next = view_;
  const auto result = next.isExpanded(ref->node) ? next.collapseAt(*ref) : next.expandAt(*ref);
  return publish(std::move(next), result);
}

std::optional<int> TreeModel::reveal(NodeId node) {
  if (publishing_) {
    return std::nullopt;
  }
  if (const auto row = view_.rowOf(node)) {
    return static_cast<int>(*row);
  }
  if (!view_.snapshot() || !view_.snapshot()->contains(node) ||
      (view_.hideRoot() && node == view_.snapshot()->root())) {
    return std::nullopt;
  }
  TreeView next = view_;
  const auto result = next.reveal(node);
  const auto row = next.rowOf(node);
  if (row && publish(std::move(next), result)) {
    return static_cast<int>(*row);
  }
  return std::nullopt;
}

bool TreeModel::publish(TreeView next, const ViewResult& result) {
  if (result.status != Status::Ok || result.change.kind != ChangeKind::Splice ||
      next.rowCount() > kMaxRows) {
    return false;
  }
  const auto& splice = result.change.splice;
  QScopedValueRollback guard(publishing_, true);
  // Qt handlers see the original projection during the about-to signal.
  // The staged projection becomes visible before Qt emits the completed signal.
  if (splice.inserted != 0) {
    beginInsertRows({}, static_cast<int>(splice.first),
                    static_cast<int>(splice.first + splice.inserted - 1));
    view_ = std::move(next);
    endInsertRows();
  } else if (splice.removed != 0) {
    beginRemoveRows({}, static_cast<int>(splice.first),
                    static_cast<int>(splice.first + splice.removed - 1));
    view_ = std::move(next);
    endRemoveRows();
  } else {
    view_ = std::move(next);
  }
  for (const auto row : result.change.iconRows) {
    const auto changed = index(static_cast<int>(row), 0);
    emit dataChanged(changed, changed, {ExpandedRole});
  }
  return true;
}

void TreeDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                         const QModelIndex& index) const {
  auto item = option;
  initStyleOption(&item, index);
  const QStyle* style = item.widget ? item.widget->style() : QApplication::style();
  const int indent = 16;
  const auto depth = index.data(TreeModel::DepthRole).toUInt();
  const int offset = static_cast<int>(std::min<std::uint64_t>(
      static_cast<std::uint64_t>(depth) * indent,
      static_cast<std::uint64_t>(std::max(0, item.rect.width() - indent))));
  item.rect.adjust(offset + indent, 0, 0, 0);
  style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);
  if (index.data(TreeModel::HasChildrenRole).toBool()) {
    QStyleOption branch;
    branch.rect = QRect(option.rect.left() + offset, option.rect.top(), indent, option.rect.height());
    branch.state = QStyle::State_Children;
    if (index.data(TreeModel::ExpandedRole).toBool()) {
      branch.state |= QStyle::State_Open;
    }
    style->drawPrimitive(QStyle::PE_IndicatorBranch, &branch, painter, item.widget);
  }
}

}  // namespace widetree::qt
