#include "filesystem.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <numeric>
#include <set>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/sysmacros.h>
#endif
#endif

namespace widetree::filesystem {
namespace {
namespace fs = std::filesystem;

std::string utf8(const fs::path& path) {
  const auto value = path.generic_u8string();
  return {reinterpret_cast<const char*>(value.data()), value.size()};
}

struct Entry {
  FileId id;
  bool directory = false;
};

Entry inspect(const fs::path& path, const fs::path& root) {
  Entry entry;
  bool linked = false;
#ifdef _WIN32
  const HANDLE handle =
      CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    throw fs::filesystem_error("open for identity", path,
                               {static_cast<int>(GetLastError()), std::system_category()});
  }
  FILE_ID_INFO id{};
  FILE_BASIC_INFO basic{};
  FILE_STANDARD_INFO standard{};
  const bool ok = GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id)) &&
                  GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) &&
                  GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard));
  const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
  CloseHandle(handle);
  if (!ok) {
    throw fs::filesystem_error("read file identity", path,
                               {static_cast<int>(error), std::system_category()});
  }
  entry.id.object[0] = id.VolumeSerialNumber;
  std::memcpy(&entry.id.object[1], id.FileId.Identifier, sizeof(id.FileId.Identifier));
  entry.id.object[3] = static_cast<std::uint64_t>(basic.CreationTime.QuadPart);
  entry.directory = standard.Directory && !(basic.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
  linked = !standard.Directory && standard.NumberOfLinks > 1;
#else
#ifdef __linux__
  struct statx info {};
  if (statx(AT_FDCWD, path.c_str(), AT_SYMLINK_NOFOLLOW,
            STATX_TYPE | STATX_INO | STATX_NLINK | STATX_BTIME, &info) == 0) {
    entry.id.object[0] = (static_cast<std::uint64_t>(info.stx_dev_major) << 32) | info.stx_dev_minor;
    entry.id.object[1] = info.stx_ino;
    if (info.stx_mask & STATX_BTIME) {
      entry.id.object[2] = static_cast<std::uint64_t>(info.stx_btime.tv_sec);
      entry.id.object[3] = info.stx_btime.tv_nsec;
    }
    entry.directory = S_ISDIR(info.stx_mode);
    linked = !entry.directory && info.stx_nlink > 1;
  } else
#endif
  {
    struct stat info {};
    if (lstat(path.c_str(), &info) != 0) {
      throw fs::filesystem_error("read file identity", path, {errno, std::generic_category()});
    }
    #ifdef __linux__
    entry.id.object[0] = (static_cast<std::uint64_t>(major(info.st_dev)) << 32) | minor(info.st_dev);
#else
    entry.id.object[0] = static_cast<std::uint64_t>(info.st_dev);
#endif
    entry.id.object[1] = static_cast<std::uint64_t>(info.st_ino);
#ifdef __APPLE__
    entry.id.object[2] = static_cast<std::uint64_t>(info.st_birthtimespec.tv_sec);
    entry.id.object[3] = static_cast<std::uint64_t>(info.st_birthtimespec.tv_nsec);
#endif
    entry.directory = S_ISDIR(info.st_mode);
    linked = !entry.directory && info.st_nlink > 1;
  }
#endif
  if (linked) {
    entry.id.linkPath = utf8(path.lexically_relative(root));
  }
  return entry;
}
}  // namespace

std::shared_ptr<const FileSnapshot> FileSnapshot::scan(const fs::path& directory) {
  const fs::path root = fs::canonical(directory);
  Entry rootEntry = inspect(root, root);
  if (!rootEntry.directory) {
    throw fs::filesystem_error("scan root", root, std::make_error_code(std::errc::not_a_directory));
  }

  struct Pending {
    fs::path path;
    NodeId parent;
  };
  struct Record {
    NodeId parent;
    std::string label;
    FileId id;
  };
  auto rootName = root.filename();
  std::vector<Record> records{
      {kInvalidNode, utf8(rootName.empty() ? root : rootName), std::move(rootEntry.id)}};
  std::vector<Pending> pending{{root, 0}};
  std::set<std::array<std::uint64_t, 4>> visitedDirectories{records.front().id.object};
  while (!pending.empty()) {
    auto visit = std::move(pending.back());
    pending.pop_back();
    const auto current = inspect(visit.path, root);
    if (!current.directory || current.id != records[visit.parent].id) {
      throw fs::filesystem_error("directory changed during scan", visit.path,
                                 std::make_error_code(std::errc::resource_unavailable_try_again));
    }
    std::vector<fs::path> children;
    for (const auto& child : fs::directory_iterator(visit.path)) {
      children.push_back(child.path());
    }
    std::sort(children.begin(), children.end());
    for (const auto& path : children) {
      if (records.size() >= kMaxNodeCount) {
        throw std::length_error("filesystem snapshot exceeds wide-tree node count");
      }
      const auto node = static_cast<NodeId>(records.size());
      auto entry = inspect(path, root);
      if (entry.directory && !visitedDirectories.insert(entry.id.object).second) {
        throw fs::filesystem_error("directory identity visited twice", path,
                                   std::make_error_code(std::errc::too_many_symbolic_link_levels));
      }
      records.push_back({visit.parent, utf8(path.filename()), std::move(entry.id)});
      if (entry.directory) {
        pending.push_back({path, node});
      }
    }
  }

  TreeBuilder builder(static_cast<NodeId>(records.size()));
  builder.setRoot(0);
  auto files = std::shared_ptr<FileSnapshot>(new FileSnapshot);
  files->identities_.reserve(records.size());
  for (NodeId node = 0; node < records.size(); ++node) {
    auto& entry = records[node];
    if (node != 0) {
      builder.addEdge(entry.parent, node);
    }
    builder.setLabel(node, entry.label);
    files->identities_.push_back(std::move(entry.id));
  }
  auto built = builder.build();
  if (!built) {
    throw std::runtime_error(built.error.detail);
  }
  files->tree_ = std::move(built.snapshot);
  files->lookup_.resize(records.size());
  std::iota(files->lookup_.begin(), files->lookup_.end(), NodeId{0});
  std::sort(files->lookup_.begin(), files->lookup_.end(), [&](NodeId a, NodeId b) {
    return files->identities_[a] < files->identities_[b];
  });
  const auto duplicate = std::adjacent_find(
      files->lookup_.begin(), files->lookup_.end(),
      [&](NodeId a, NodeId b) { return files->identities_[a] == files->identities_[b]; });
  if (duplicate != files->lookup_.end()) {
    throw std::runtime_error("duplicate filesystem identity during scan");
  }
  return files;
}

std::optional<NodeId> FileSnapshot::nodeOf(const FileId& identity) const {
  const auto found = std::lower_bound(lookup_.begin(), lookup_.end(), identity,
                                      [&](NodeId node, const FileId& key) {
                                        return identities_[node] < key;
                                      });
  if (found != lookup_.end() && identities_[*found] == identity) {
    return *found;
  }
  return std::nullopt;
}

std::optional<NodeId> FileSnapshot::findName(std::string_view name) const {
  for (NodeId node = 1; node < tree_->nodeCount(); ++node) {
    if (tree_->label(node) == name) {
      return node;
    }
  }
  return std::nullopt;
}

ViewState capture(const FileSnapshot& files, const TreeView& view,
                  std::optional<NodeId> selected) {
  if (view.snapshot() != files.tree()) {
    throw std::invalid_argument("state and filesystem snapshot must match");
  }
  ViewState state;
  for (NodeId node = 0; node < files.tree()->nodeCount(); ++node) {
    if (view.isExpanded(node)) {
      state.expanded.push_back(files.identity(node));
    }
  }
  if (selected && files.tree()->contains(*selected)) {
    state.selected = files.identity(*selected);
  }
  return state;
}

TreeView restore(const FileSnapshot& files, const ViewState& state, ViewConfig config) {
  TreeView view;
  view.reset(files.tree(), config);
  if (state.expanded.empty()) {
    return view;
  }
  const auto& tree = *files.tree();
  std::vector<bool> desired(tree.nodeCount(), false);
  for (const auto& id : state.expanded) {
    if (const auto node = files.nodeOf(id);
        node && tree.topology(*node).childCount != 0 && (!config.hideRoot || *node != tree.root())) {
      desired[*node] = true;
    }
  }

  std::vector<NodeId> temporary;
  // scan() gives ancestors lower NodeIds, even when sibling order changes on rename.
  for (NodeId node = 0; node < tree.nodeCount(); ++node) {
    if (!desired[node]) {
      continue;
    }
    if (!view.isVisible(node)) {
      for (auto parent = tree.topology(node).parent; parent != kInvalidNode;
           parent = tree.topology(parent).parent) {
        if (config.hideRoot && parent == tree.root()) {
          break;
        }
        if (!desired[parent] && !view.isExpanded(parent)) {
          temporary.push_back(parent);
        }
      }
      if (view.reveal(node).status != Status::Ok) {
        throw std::logic_error("cannot reveal a saved filesystem expansion");
      }
    }
    const auto row = view.rowOf(node);
    if (!row || view.expandAt(*view.rowRef(*row)).status != Status::Ok) {
      throw std::logic_error("cannot restore a saved filesystem expansion");
    }
  }
  std::sort(temporary.rbegin(), temporary.rend());
  for (const auto node : temporary) {
    const auto row = view.rowOf(node);
    if (!row || view.collapseAt(*view.rowRef(*row)).status != Status::Ok) {
      throw std::logic_error("cannot close a temporary filesystem expansion");
    }
  }
  return view;
}

std::optional<RowIndex> selectedRow(const FileSnapshot& files, const TreeView& view,
                                    const ViewState& state) {
  if (state.selected && view.snapshot() == files.tree()) {
    if (const auto node = files.nodeOf(*state.selected)) {
      return view.rowOf(*node);
    }
  }
  return std::nullopt;
}

}  // namespace widetree::filesystem
