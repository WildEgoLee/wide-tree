#include <widetree/widetree.hpp>

int main() {
  widetree::TreeBuilder builder(3);
  builder.setRoot(0);
  builder.addEdge(0, 1);
  builder.addEdge(1, 2);
  builder.setLabel(2, "leaf");
  const auto built = builder.build();
  if (!built) {
    return 1;
  }

  widetree::TreeView view;
  if (view.reset(built.snapshot).status != widetree::Status::Ok ||
      view.reveal(2).status != widetree::Status::Ok || view.rowCount() != 3 ||
      view.rowOf(2) != 2 || view.isExpanded(2)) {
    return 2;
  }
  widetree::VisibleRow last[1];
  if (view.getVisibleRows(2, last) != 1 || last[0].id != 2 || last[0].label != "leaf") {
    return 3;
  }
  return 0;
}
