#include "filesystem.hpp"
#include "fixture.hpp"
#include "tree_model.hpp"

#include <QAbstractItemModelTester>
#include <QApplication>
#include <QPersistentModelIndex>
#include <QTableView>

#include <iostream>

using namespace widetree;
namespace files = widetree::filesystem;
using test::require;

int main(int argc, char** argv) try {
  QApplication app(argc, argv);
  test::Directory directory;
  const auto& root = directory.path;
  test::fs::create_directories(root / "folder" / "nested");
  test::touch(root / "folder" / "nested" / "needle");
  test::touch(root / "last");
  test::touch(root / "remove");
  auto initial = files::FileSnapshot::scan(root);
  const auto folder = *initial->findName("folder");
  const auto needle = *initial->findName("needle");
  const auto last = *initial->findName("last");
  qt::TreeModel model;
  QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);
  QTableView widget;
  widget.setModel(&model);
  qt::TreeDelegate delegate;
  widget.setItemDelegate(&delegate);
  widget.show();
  auto projection = files::restore(*initial, {}, ViewConfig{true});
  require(model.replace(std::move(projection)), "initial Qt snapshot");
  auto folderIndex = model.index(static_cast<int>(*model.projection().rowOf(folder)), 0);
  auto persistent = QPersistentModelIndex(
      model.index(static_cast<int>(*model.projection().rowOf(last)), 0));
  const auto oldRows = model.rowCount();
  const auto oldLastRow = persistent.row();
  int insertsStarted = 0;
  int insertsFinished = 0;
  int removesStarted = 0;
  int removesFinished = 0;
  int iconChanges = 0;
  QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeInserted,
                   [&](const QModelIndex& parent, int first, int end) {
    require(!parent.isValid() && first == folderIndex.row() + 1 && end == first + 1,
            "insert notification range");
    require(model.rowCount() == oldRows && persistent.row() == oldLastRow &&
                persistent.data(qt::TreeModel::NodeIdRole).toUInt() == last &&
                !folderIndex.data(qt::TreeModel::ExpandedRole).toBool(),
            "about-to insert observes old projection");
    require(!model.toggle(folderIndex) && !model.reveal(needle), "reject reentrant changes");
    ++insertsStarted;
  });
  QObject::connect(&model, &QAbstractItemModel::rowsInserted,
                   [&](const QModelIndex&, int first, int end) {
    require(model.rowCount() == oldRows + 2 && persistent.row() == oldLastRow + 2 &&
                model.index(end, 0).data(qt::TreeModel::NodeIdRole).toUInt() == needle &&
                first + 1 == end, "inserted observes new projection");
    ++insertsFinished;
  });
  QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved,
                   [&](const QModelIndex&, int first, int end) {
    require(model.rowCount() == oldRows + 2 && first == folderIndex.row() + 1 &&
                model.index(end, 0).data(qt::TreeModel::NodeIdRole).toUInt() == needle &&
                !model.toggle(folderIndex), "about-to remove observes old projection");
    ++removesStarted;
  });
  QObject::connect(&model, &QAbstractItemModel::rowsRemoved,
                   [&](const QModelIndex&, int, int) {
    require(model.rowCount() == oldRows && persistent.row() == oldLastRow,
            "removed observes new projection");
    ++removesFinished;
  });
  QObject::connect(&model, &QAbstractItemModel::dataChanged,
                   [&](const QModelIndex& first, const QModelIndex& end, const QList<int>& roles) {
    require(first == folderIndex && end == first && roles.contains(qt::TreeModel::ExpandedRole),
            "anchor icon notification");
    ++iconChanges;
  });
  const auto found = model.reveal(needle);
  require(found.has_value() && model.reveal(needle) == found, "single Qt reveal splice");
  app.processEvents();
  require(model.toggle(folderIndex) && !model.projection().rowOf(needle), "Qt collapse");
  require(insertsStarted == 1 && insertsFinished == 1 && removesStarted == 1 &&
              removesFinished == 1 && iconChanges == 2, "paired notifications");

  widget.selectionModel()->setCurrentIndex(persistent, QItemSelectionModel::ClearAndSelect);
  auto state = files::capture(*initial, model.projection(), last);
  test::fs::rename(root / "last", root / "renamed");
  test::fs::remove(root / "remove");
  test::touch(root / "added");
  auto replacement = files::FileSnapshot::scan(root);
  require(replacement->findName("added").has_value() && !replacement->findName("remove"),
          "snapshot replacement includes file additions and deletions");
  const auto previousId = initial->tree()->id();
  int resetStarted = 0;
  int resetFinished = 0;
  QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, [&] {
    require(model.projection().snapshot()->id() == previousId && persistent.isValid(),
            "about-to reset observes old snapshot");
    ++resetStarted;
  });
  QObject::connect(&model, &QAbstractItemModel::modelReset, [&] {
    require(model.projection().snapshot() == replacement->tree() && !persistent.isValid(),
            "reset observes replacement and invalidated index");
    ++resetFinished;
  });
  require(model.replace(files::restore(*replacement, state, ViewConfig{true})), "replace snapshot");
  const auto row = files::selectedRow(*replacement, model.projection(), state);
  require(row.has_value(), "restored stable selection");
  widget.selectionModel()->setCurrentIndex(model.index(static_cast<int>(*row), 0),
                                           QItemSelectionModel::ClearAndSelect);
  require(widget.currentIndex().data().toString() == QStringLiteral("renamed") &&
              resetStarted == 1 && resetFinished == 1, "Qt state restored after reset");
  app.processEvents();
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
