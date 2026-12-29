#include "../../sdk/content/native/common/basestore.h"

namespace BaseStore {
std::shared_ptr<Lock> tryExclusiveLock(const std::filesystem::path& path);
}
