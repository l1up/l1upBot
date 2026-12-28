#include "update_checker.hpp"

#include "../includes.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

#include <algorithm>
#include <chrono>
#include <string>

using namespace geode::prelude;

namespace {

    constexpr auto latestUrl = "https://github.com/l1up/l1upBot/releases/latest";
    constexpr auto apiUrl = "https://api.github.com/repos/l1up/l1upBot/releases/latest";

    UpdateChecker::Status current = UpdateChecker::Status::Unknown;

    // "https://github.com/l1up/l1upBot/releases/tag/2.4.0" -> "2.4.0"
    std::string tagFromUrl(std::string const& url) {
        std::string const marker = "/releases/tag/";
        auto at = url.find(marker);
        if (at == std::string::npos) return "";

        std::string tag = url.substr(at + marker.size());
        return tag.substr(0, tag.find_first_of("/?# \r\n"));
    }

    // "2.5" counts as "2.5.0", the parser wants all three numbers.
    std::string fullVersion(std::string tag) {
        if (std::count(tag.begin(), tag.end(), '.') == 1 && tag.find('-') == std::string::npos) tag += ".0";
        return tag;
    }

    // The menu may have been opened before the answer came in.
    void updateMenu() {
        if (auto* layer = Global::get().layer)
            static_cast<RecordLayer*>(layer)->updateVersionStatus();
    }

    // False if the tag isn't a version.
    bool compare(std::string const& tag) {
        if (tag.empty()) return false;

        auto parsed = VersionInfo::parse(fullVersion(tag));
        if (!parsed) {
            log::warn("Update check: can't read the version \"{}\"", tag);
            return false;
        }

        auto latest = parsed.unwrap();
        auto installed = Mod::get()->getVersion();

        if (installed < latest) current = UpdateChecker::Status::Outdated;
        else if (installed > latest) current = UpdateChecker::Status::Developer;
        else current = UpdateChecker::Status::UpToDate;

        log::info("Update check: installed {}, latest release {}", installed.toVString(), latest.toVString());
        return true;
    }

    web::WebRequest makeRequest() {
        web::WebRequest request;
        request.userAgent("l1upBot");
#if L1UP_GD_2091
        request.timeout(asp::Duration::fromSecs(15));
#else
        request.timeout(std::chrono::seconds(15));
#endif
        return request;
    }

    void askApi() {
        async::spawn(makeRequest().get(apiUrl), [](web::WebResponse response) {
            std::string tag;
            if (response.ok()) {
                if (auto json = response.json())
                    tag = json.unwrap()["tag_name"].asString().unwrapOr("");
            }

            if (compare(tag)) updateMenu();
            else log::warn("Update check failed (code {})", response.code());
        });
    }

    void check() {
        // GitHub answers this address with a redirect to the release's own page, and
        // that one has the version in it. No need to load the page itself.
        auto request = makeRequest();
        request.followRedirects(false);

        async::spawn(request.get(latestUrl), [](web::WebResponse response) {
            auto location = response.header("location");
            if (!location) location = response.header("Location");

            if (location && compare(tagFromUrl(std::string(location->data(), location->size()))))
                updateMenu();
            else
                askApi();
        });
    }

}

$on_game(Loaded) {
    check();
}

UpdateChecker::Status UpdateChecker::status() {
    return current;
}

void UpdateChecker::openLatestRelease() {
    web::openLinkInBrowser(latestUrl);
}
