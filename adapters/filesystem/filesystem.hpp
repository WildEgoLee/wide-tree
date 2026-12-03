#pragma once

#include <widetree/widetree.hpp>

#include <array>
#include <compare>
#include <filesystem>
#include <string>

namespace widetree::filesystem {

struct FileId {
  std::array<std::uint64_t, 4> object{};
  std::string linkPath;
  auto operator<=>(const FileId&) const = default;
};

class FileSnapshot {
 public:
  // The caller can build a complete replacement on a worker and publish it as one object.
  static std::shared_ptr<const FileSnapshot> scan(const std::filesystem::path& root);

  const std::shared_ptr<const TreeSnapshot>& tree() const { return tree_; }
  const FileId& identity(NodeId node) const { return identities_.at(node); }
  std::optional<NodeId> nodeOf(const FileId& identity) const;
  // First exact name among entries below the scan root, in snapshot NodeId order.
  std::optional<NodeId> findName(std::string_view name) const;

 private:
  FileSnapshot() = default;

  std::shared_ptr<const TreeSnapshot> tree_;
  std::vector<FileId> identities_;
  std::vector<NodeId> lookup_;
};

struct ViewState {
  std::vector<FileId> expanded;
  std::optional<FileId> selected;
};

ViewState capture(const FileSnapshot& files, const TreeView& view,
                  std::optional<NodeId> selected);
TreeView restore(const FileSnapshot& files, const ViewState& state,
                 ViewConfig config = {});
std::optional<RowIndex> selectedRow(const FileSnapshot& files, const TreeView& view,
                                    const ViewState& state);

}  // namespace widetree::filesystem
