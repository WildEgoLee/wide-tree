#include "filesystem.hpp"
#include "tree_model.hpp"

#include <QApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

#include <chrono>
#include <future>
#include <iostream>

namespace files = widetree::filesystem;
using widetree::NodeId;
using widetree::RowIndex;
using widetree::TreeView;

struct Refresh {
  std::shared_ptr<const files::FileSnapshot> snapshot;
  TreeView view;
  files::ViewState state;
};

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  if (app.arguments().size() != 2) {
    std::cerr << "usage: widetree_filesystem_browser DIRECTORY\n";
    return 2;
  }
  const auto path = std::filesystem::path(app.arguments()[1].toStdU16String());
  QWidget window;
  window.setWindowTitle(QStringLiteral("wide-tree filesystem browser"));
  auto* layout = new QVBoxLayout(&window);
  auto* search = new QLineEdit(&window);
  search->setPlaceholderText(QStringLiteral("Find exact file or folder name"));
  auto* refresh = new QPushButton(QStringLiteral("Refresh"), &window);
  auto* status = new QLabel(&window);
  status->setTextFormat(Qt::PlainText);
  auto* table = new QTableView(&window);
  auto* model = new widetree::qt::TreeModel(table);
  table->setModel(model);
  table->setItemDelegate(new widetree::qt::TreeDelegate(table));
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  table->verticalHeader()->setDefaultSectionSize(22);
  table->verticalHeader()->hide();
  table->horizontalHeader()->setStretchLastSection(true);
  table->horizontalHeader()->hide();
  table->setShowGrid(false);
  table->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
  layout->addWidget(search);
  layout->addWidget(refresh);
  layout->addWidget(table);
  layout->addWidget(status);
  window.resize(700, 550);

  std::shared_ptr<const files::FileSnapshot> snapshot;
  std::future<Refresh> work;
  QTimer poll;
  auto select = [&](RowIndex row) {
    const auto index = model->index(static_cast<int>(row), 0);
    table->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    table->scrollTo(index, QAbstractItemView::EnsureVisible);
  };
  auto startRefresh = [&] {
    if (work.valid()) {
      return;
    }
    files::ViewState state;
    if (snapshot) {
      std::optional<NodeId> current;
      if (const auto index = table->currentIndex(); index.isValid()) {
        current = index.data(widetree::qt::TreeModel::NodeIdRole).toUInt();
      }
      state = files::capture(*snapshot, model->projection(), current);
    }
    table->setEnabled(false);
    refresh->setEnabled(false);
    search->setEnabled(false);
    status->setText(QStringLiteral("Scanning filesystem…"));
    work = std::async(std::launch::async, [path, state = std::move(state)]() mutable {
      auto next = files::FileSnapshot::scan(path);
      auto view = files::restore(*next, state, widetree::ViewConfig{true});
      return Refresh{std::move(next), std::move(view), std::move(state)};
    });
    poll.start(30);
  };
  QObject::connect(&poll, &QTimer::timeout, [&] {
    if (work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
      return;
    }
    poll.stop();
    try {
      auto next = work.get();
      if (!model->replace(std::move(next.view))) {
        throw std::runtime_error("snapshot exceeds Qt row range");
      }
      snapshot = std::move(next.snapshot);
      if (auto row = files::selectedRow(*snapshot, model->projection(), next.state)) {
        select(*row);
      }
      status->setText(QStringLiteral("%1 filesystem entries").arg(snapshot->tree()->nodeCount()));
    } catch (const std::exception& error) {
      status->setText(QString::fromUtf8(error.what()));
    }
    table->setEnabled(static_cast<bool>(snapshot));
    search->setEnabled(static_cast<bool>(snapshot));
    refresh->setEnabled(true);
  });
  QObject::connect(refresh, &QPushButton::clicked, startRefresh);
  QObject::connect(table, &QTableView::doubleClicked, model, &widetree::qt::TreeModel::toggle);
  QObject::connect(search, &QLineEdit::returnPressed, [&] {
    if (!snapshot) {
      return;
    }
    const auto name = search->text().toUtf8();
    if (auto node = snapshot->findName({name.constData(), static_cast<std::size_t>(name.size())})) {
      if (auto row = model->reveal(*node)) {
        select(static_cast<RowIndex>(*row));
        status->setText(QStringLiteral("Selected %1").arg(search->text()));
        return;
      }
    }
    status->setText(QStringLiteral("No visible match"));
  });

  window.show();
  startRefresh();
  return app.exec();
}
