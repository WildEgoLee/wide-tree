#pragma once

#include <widetree/widetree.hpp>

#include <QAbstractTableModel>
#include <QStyledItemDelegate>

namespace widetree::qt {

class TreeModel final : public QAbstractTableModel {
 public:
  enum Role { DepthRole = Qt::UserRole + 1, ExpandedRole, HasChildrenRole, NodeIdRole };

  explicit TreeModel(QObject* parent = nullptr) : QAbstractTableModel(parent) {}
  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

  const TreeView& projection() const { return view_; }
  bool replace(TreeView view);
  bool toggle(const QModelIndex& index);
  std::optional<int> reveal(NodeId node);

 private:
  bool publish(TreeView next, const ViewResult& result);
  TreeView view_;
  bool publishing_ = false;
};

class TreeDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override;
};

}  // namespace widetree::qt
