#include "filesystem.hpp"
#include "fixture.hpp"

#include <future>
#include <iostream>

using namespace widetree;
namespace files = widetree::filesystem;
using test::require;

int main() try {
  test::Directory directory;
  const auto root = directory.path;
  test::fs::create_directories(root / "middle" / "inner");
  test::touch(root / "middle" / "inner" / "leaf");
  test::touch(root / "remove");
  test::touch(root / "select");
  test::touch(root / root.filename());
#ifndef _WIN32
  test::fs::create_directory_symlink(root, root / "loop");
  test::fs::create_hard_link(root / "select", root / "link");
#endif
  auto first = files::FileSnapshot::scan(root);
  const auto find = [](const auto& snapshot, const char* name) {
    const auto node = snapshot->findName(name);
    require(node.has_value(), name);
    return *node;
  };
  const auto middle = find(first, "middle");
  const auto inner = find(first, "inner");
  const auto leaf = find(first, "leaf");
  const auto selected = find(first, "select");
  const auto rootNamedChild = first->findName(first->tree()->label(0));
  require(rootNamedChild && *rootNamedChild != 0, "root-named child is searchable");
#ifndef _WIN32
  require(first->identity(selected) != first->identity(find(first, "link")), "hard links have distinct rows");
  require(first->tree()->topology(find(first, "loop")).childCount == 0, "symlink is a leaf");
#endif
  const auto leafKey = first->identity(leaf);
  const auto deletedKey = first->identity(find(first, "remove"));
  const auto selectedKey = first->identity(selected);

  TreeView view;
  view.reset(first->tree());
  TreeView sibling;
  sibling.reset(first->tree());
  require(view.reveal(leaf).status == Status::Ok, "search opens ancestors");
  require(view.isExpanded(middle) && view.isExpanded(inner), "ancestor preferences");
  const auto closing = view.rowRef(*view.rowOf(middle));
  require(view.collapseAt(*closing).status == Status::Ok, "close middle");
  require(view.isExpanded(inner) && !view.isVisible(inner), "hidden preference");
  require(!sibling.isExpanded(0), "shared snapshot and independent views");

  const auto state = files::capture(*first, view, selected);
  const auto oldLabel = first->tree()->label(leaf);
  test::fs::rename(root / "middle", root / "renamed");
  test::fs::rename(root / "renamed" / "inner" / "leaf", root / "renamed" / "inner" / "renamed-leaf");
  test::fs::remove(root / "remove");
  test::touch(root / "added");
  auto task = std::async(std::launch::async, [root] { return files::FileSnapshot::scan(root); });
  auto replacement = task.get();
  require(oldLabel == "leaf" && view.snapshot() == first->tree(), "old immutable snapshot survives refresh");
  require(first->tree()->id() != replacement->tree()->id(), "fresh snapshot id");
  const auto newLeaf = find(replacement, "renamed-leaf");
  require(replacement->nodeOf(leafKey) == newLeaf, "rename across directory and file preserves identity");
  require(!replacement->nodeOf(deletedKey), "deleted identity unavailable");
  require(replacement->nodeOf(selectedKey).has_value(), "selected identity survives");
  require(!replacement->findName("leaf") && !replacement->findName("remove"), "stale search result removed");
  require(find(replacement, "added") < replacement->tree()->nodeCount(), "added file indexed");

  auto restored = files::restore(*replacement, state);
  const auto renamed = find(replacement, "renamed");
  const auto innerNow = find(replacement, "inner");
  require(!restored.isExpanded(renamed) && restored.isExpanded(innerNow) && !restored.isVisible(innerNow),
          "restore hidden expansion without opening ancestor");
  const auto selectedRow = files::selectedRow(*replacement, restored, state);
  require(selectedRow && restored.rowRef(*selectedRow)->node == find(replacement, "select"), "selection migrated");
  auto deletedSelection = state;
  deletedSelection.selected = deletedKey;
  require(!files::selectedRow(*replacement, restored, deletedSelection), "deleted selection cleared");
  require(restored.expandAt(*closing).status == Status::StaleSnapshot, "old RowRef rejected");
  require(restored.reveal(newLeaf).status == Status::Ok, "search after replacement");
  require(restored.isVisible(newLeaf) && !restored.isExpanded(newLeaf), "search preserves leaf preference");

  auto hidden = files::restore(*replacement, state, ViewConfig{true});
  require(hidden.isExpanded(innerNow) && !hidden.isVisible(innerNow), "hidden-root restore");
  require(!hidden.isExpanded(replacement->tree()->root()) && hidden.checkInvariants() == nullptr,
          "hidden root remains implicit");
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
