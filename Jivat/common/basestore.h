#include "../../sdk/content/native/common/basestore.h"

namespace BaseStore {
std::filesystem::path animationPath(std::string_view fingerprint);
void prepareAnimations(std::string_view fingerprint, const Import& verify, const Import& cook);
std::filesystem::path skinPath(std::string_view fingerprint);
void prepareSkins(std::string_view fingerprint, const Import& verify, const Import& cook);
std::shared_ptr<Lock> exclusiveLock(const std::filesystem::path& path);
std::shared_ptr<Lock> tryExclusiveLock(const std::filesystem::path& path);
}
