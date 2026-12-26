#include "ConsoleService.h"
#include <algorithm>
#include <utility>
namespace prg32 {
namespace {
/** url_text_valid() of prg32_web.c: printable ASCII without spaces, quotes or backslashes. */
bool urlTextValid(const std::string& url) {
    return std::all_of(
        url.begin(), url.end(), [](char c) { return c > ' ' && c <= '~' && c != '"' && c != '\\'; });
}
/** store_word_valid() of prg32_web.c: an id or version, with no character that means something in a URL. */
bool storeWordValid(const std::string& text, size_t maximumWithNul) {
    if (text.empty() || text.size() >= maximumWithNul)
        return false;
    return std::all_of(text.begin(), text.end(), [](char c) {
        const bool digit = c >= '0' && c <= '9';
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        return digit || letter || c == '.' || c == '_' || c == '-';
    });
}
} // namespace
int ConsoleService::webGet(const std::string& url) {
    const bool knownScheme =
        url.starts_with("http://") || url.starts_with("https://") || url.starts_with("store:/");
    if (!knownScheme || url.size() >= WebUrlMax || !urlTextValid(url))
        return WebErrorUrl;
    Request request;
    request.url = url;
    const int opened = open(std::move(request));
    if (opened == 0)
        beginGet(url);
    return opened;
}
int ConsoleService::storeInstall(const std::string& id, const std::string& version, int slot) {
    if (!storeWordValid(id, StoreIdMax) || !storeWordValid(version, StoreVersionMax))
        return WebErrorUrl;
    // StoreToCard is refused too: no card is mounted.
    if (slot < 0 || slot >= SlotCount || !slotEmpty(slot))
        return WebErrorSlot;
    Request request;
    request.install = true;
    const int opened = open(std::move(request));
    if (opened == 0)
        beginInstall(id, version, slot);
    return opened;
}
int ConsoleService::open(Request request) {
    webClose();
    if (installRunsOn_)
        return WebErrorBusy;
    request_ = std::move(request);
    return 0;
}
int ConsoleService::webStatus() const {
    if (!request_)
        return WebErrorIdle;
    return request_->finished ? request_->status : 0;
}
const std::vector<uint8_t>* ConsoleService::webBody() const {
    return request_ && request_->finished ? &request_->body : nullptr;
}
std::optional<std::string> ConsoleService::webUrl() const {
    if (!request_ || !request_->finished || request_->install)
        return std::nullopt;
    return request_->url;
}
void ConsoleService::webClose() {
    if (!request_)
        return;
    const bool running = !request_->finished;
    const bool install = request_->install;
    request_.reset();
    if (!running)
        return;
    if (install)
        installRunsOn_ = true;
    else
        abandonGet();
}
void ConsoleService::finish(int status, std::vector<uint8_t> body, const std::string& url) {
    if (installRunsOn_) {
        installRunsOn_ = false;
        return;
    }
    if (!request_ || request_->finished)
        return;
    request_->finished = true;
    request_->status = status;
    if (status > 0 || request_->install)
        request_->body = std::move(body);
    if (!url.empty())
        request_->url = url;
}
const std::vector<uint8_t>* ConsoleService::storedIcon(uint8_t) {
    return nullptr;
}
std::optional<StoredCartridge> ConsoleService::storedCartridge(int) {
    return std::nullopt;
}
int ConsoleService::loadedSlot() const {
    return -1;
}
int ConsoleService::storedCount() {
    int count = 0;
    for (int slot = 0; slot < SlotCount; ++slot) {
        if (storedCartridge(slot))
            ++count;
    }
    return count;
}
int ConsoleService::defaultSlot() {
    const int slot = savedDefaultSlot();
    const bool usable = slot >= 0 && slot < SlotCount && storedCartridge(slot);
    return usable ? slot : -1;
}
int ConsoleService::setDefaultSlot(int slot) {
    if (slot >= SlotCount || (slot >= 0 && !storedCartridge(slot)))
        return -1;
    return saveDefaultSlot(std::max(slot, -1)) ? 0 : -1;
}
int ConsoleService::savedDefaultSlot() const {
    return -1;
}
bool ConsoleService::saveDefaultSlot(int slot) {
    // Without storage only "no default" can be kept.
    return slot < 0;
}
void ConsoleService::beginGet(const std::string&) {
    finish(WebErrorConnect, {});
}
void ConsoleService::beginInstall(const std::string&, const std::string&, int) {
    finish(WebErrorConnect, {});
}
bool ConsoleService::slotEmpty(int) const {
    return true;
}
} // namespace prg32
