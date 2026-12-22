#include "HostInternal.h"
#include "HttpClient.h"
#include "I18n.h"
#include <thread>
#include <winsock2.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::abort(); } } while (0)

namespace tv {
struct SessionAccessTestAccess {
    static void message(Session& s, const std::string& text) {
        Session::onDataChannelMessageCb(&s, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    }
    static void binary(Session& s, char code = 'A') {
        const uint8_t key[] = {5, 0, 0, 4, 'K', 'e', 'y', static_cast<uint8_t>(code)};
        Session::onDataChannelMessageCb(&s, key, sizeof(key));
    }
    static uint64_t sasTimestamp(Session& s) { return s.lastSasReqMs_.load(); }
};
}
using namespace tv;
using namespace tv::host_detail;
struct Sink {
    std::vector<INPUT> events;
    static void receive(void* ctx, UINT count, const INPUT* input) {
        auto& out = static_cast<Sink*>(ctx)->events;
        out.insert(out.end(), input, input + count);
    }
};
static bool allowed(HostState& state, Req req, bool direct, int expectedStatus = 200) {
    Res res;
    const bool ok = enforceSessionAccess(req, res, direct, state);
    CHECK(res.status == expectedStatus);
    if (expectedStatus == 403 && res.body.find("view-only") != std::string::npos)
        CHECK(res.body.find("\"code\":\"view-only\"") != std::string::npos);
    return ok;
}
int main() {
    WSADATA wsa{}; CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    HostState state;
    state.local = [](const Req& req) { return req.remote_addr == "local-admin"; };
    Display display{}; display.id = "fixture"; display.bounds = RECT{0, 0, 1920, 1080};
    Sink sink;
    auto restricted = std::make_shared<Session>(state.rtc, display, 60, 25000000, false, Sink::receive, &sink);
    CHECK(restricted->valid());
    // Downgrade releases held input; host and requested policy combine without remote relaxation.
    SessionAccessTestAccess::binary(*restricted);
    CHECK(sink.events.size() == 1);
    restricted->setAccess(true, false);
    CHECK(restricted->viewOnly() && !restricted->requestedViewOnly());
    CHECK(sink.events.size() == 2 && (sink.events.back().ki.dwFlags & KEYEVENTF_KEYUP));
    SessionAccessTestAccess::binary(*restricted);
    SessionAccessTestAccess::message(*restricted, R"({"type":"key","action":"down","code":"KeyB"})");
    SessionAccessTestAccess::message(*restricted, "sas");
    // Text and magnify use the upstream binary opcodes and obey the same policy.
    const std::string textFrame("\x07\x01\x00x", 4);
    SessionAccessTestAccess::message(*restricted, textFrame);
    std::string magnifyFrame(11, '\0');
    magnifyFrame[0] = 0x08;
    const float magnifyAmount = 1.0f;
    std::memcpy(magnifyFrame.data() + 7, &magnifyAmount, sizeof(magnifyAmount));
    SessionAccessTestAccess::message(*restricted, magnifyFrame);
    CHECK(sink.events.size() == 2 && SessionAccessTestAccess::sasTimestamp(*restricted) == 0);
    restricted->stats->forceKeyFrame.store(false);
    SessionAccessTestAccess::message(*restricted, "request-keyframe");
    CHECK(restricted->stats->forceKeyFrame.load());
    restricted->setAccess(false, true); CHECK(restricted->viewOnly());
    restricted->setAccess(false, false); CHECK(!restricted->viewOnly());
    SessionAccessTestAccess::binary(*restricted, 'B');
    CHECK(sink.events.size() == 3);
    SessionAccessTestAccess::message(*restricted, textFrame);
    CHECK(sink.events.size() == 5);
    SessionAccessTestAccess::message(*restricted, magnifyFrame);
    CHECK(sink.events.size() > 5);
    restricted->setAccess(false, true);
    auto unrestricted = std::make_shared<Session>(state.rtc, display, 60, 25000000);
    state.sessions.emplace("restricted", Active{"100.64.1.2", {}, {}, false, restricted});
    state.sessions.emplace("unrestricted", Active{"100.64.1.2", {}, {}, false, unrestricted});
    Req req; req.method = "POST"; req.headers["x-forwarded-for"] = "100.64.1.2";
    // Missing headers cannot bypass a restricted session, even with another unrestricted session.
    for (const auto* path : {"/api/clipboard", "/api/files/upload", "/api/files/download", "/api/drop-target", "/api/wake", "/api/update/install", "/api/control-state", "/api/displays", "/api/displays/a/mode"}) {
        req.path = path; CHECK(!allowed(state, req, false, 403));
    }
    req.path = "/api/clipboard"; req.headers["x-tailremote-session"] = "unrestricted";
    CHECK(allowed(state, req, false));
    req.headers["x-tailremote-session"] = "restricted"; CHECK(!allowed(state, req, false, 403));
    req.headers["x-tailremote-session"] = "unknown"; CHECK(!allowed(state, req, false, 403));
    req.headers["x-tailremote-session"] = "unrestricted";
    req.headers["x-forwarded-for"] = "100.64.1.3"; CHECK(!allowed(state, req, false, 403));
    req.headers["x-forwarded-for"] = "100.64.1.2";
    for (const auto* path : {"/api/sessions/restricted/stream", "/api/sessions/restricted/display", "/api/sessions/restricted/access"}) {
        req.path = path; req.headers["x-tailremote-session"] = "restricted"; CHECK(allowed(state, req, false));
    }
    req.headers["x-tailremote-session"] = "unrestricted";
    CHECK(!allowed(state, req, false, 403)); // Header must match routed session.
    state.viewOnly = true; req.path = "/api/clipboard"; CHECK(!allowed(state, req, false, 403));
    req.remote_addr = "local-admin"; CHECK(allowed(state, req, false));
    req.remote_addr.clear(); req.headers["cookie"] = "tr_direct=cookieA";
    state.directCookies.push_back("cookieA");
    CHECK(isDirectCookieValid(req, state));
    state.directCfg.token = "reusable-token";
    req.headers["cookie"] = "tr_direct=reusable-token"; CHECK(!isDirectCookieValid(req, state));
    req.headers["cookie"] = "tr_direct=cookieA"; state.directCookies.clear(); CHECK(!isDirectCookieValid(req, state));
    state.sessions.clear(); restricted.reset(); unrestricted.reset();
    // Exercise the actual direct authentication middleware over a loopback HTTP server.
    state.viewOnly = false; state.directCfg.enabled = true; state.directCfg.token = "Exact-Token_123";
    http::Server server; CHECK(server.wsaOk()); registerDirectAuth(server, state);
    server.Get("/api/probe", [](const Req&, Res& res) { replyEmpty(res); });
    registerSessionRoutes(server, true, state);
    const int port = server.bind_to_any_port("127.0.0.1"); CHECK(port > 0);
    std::thread listener([&] { server.listen_after_bind(); });
    const std::wstring origin = L"Origin: http://127.0.0.1:" + std::to_wstring(port) + L"\r\nContent-Type: application/json\r\n";
    auto auth = [&](const std::string& token) {
        http::RequestOptions opts; opts.method = L"POST"; opts.path = L"/api/auth";
        opts.headers = origin.c_str(); opts.responseHeaderName = L"Set-Cookie";
        auto body = MutJsonDoc::object(); body.root().set("token", token);
        const auto serialized = body.dump(); opts.body = serialized;
        return http::requestDirect(L"127.0.0.1", static_cast<uint16_t>(port), opts);
    };
    auto bad = auth("exact-token_123"); CHECK(bad.transportOk && bad.status == 401);
    auto good = auth("Exact-Token_123"); CHECK(good.transportOk && good.status == 200);
    CHECK(!good.responseHeader.empty());
    const auto fullCookie = i18n::toUtf8(good.responseHeader);
    CHECK(fullCookie.find("HttpOnly") != std::string::npos);
    CHECK(fullCookie.find("Exact-Token_123") == std::string::npos);
    const auto cookiePair = fullCookie.substr(0, fullCookie.find(';'));
    auto probe = [&](const std::string& cookie) {
        http::RequestOptions opts; opts.path = L"/api/probe";
        const auto headers = L"Cookie: " + i18n::toWide(cookie) + L"\r\n"; opts.headers = headers.c_str();
        return http::requestDirect(L"127.0.0.1", static_cast<uint16_t>(port), opts);
    };
    CHECK(probe(cookiePair).status == 200);
    // Production session routes accept UUID-style hexadecimal IDs, matching /api/offer.
    const auto ownerCookie = cookiePair.substr(cookiePair.find('=') + 1);
    auto directSession = std::make_shared<tv::Session>(state.rtc, display, 60, 25000000);
    { std::lock_guard lock(state.mutex); state.sessions.emplace("abcdef01-2345-6789-abcd-0123456789ab", Active{ownerCookie, {}, {}, true, directSession}); }
    auto access = [&](const std::string& cookie, const std::string& body, const wchar_t* path = L"/api/sessions/abcdef01-2345-6789-abcd-0123456789ab/access") {
        http::RequestOptions opts; opts.method = L"POST"; opts.path = path;
        const auto headers = origin + L"Cookie: " + i18n::toWide(cookie) + L"\r\nX-TailRemote-Session: abcdef01-2345-6789-abcd-0123456789ab\r\n";
        opts.headers = headers.c_str(); opts.body = body;
        return http::requestDirect(L"127.0.0.1", static_cast<uint16_t>(port), opts);
    };
    auto accessResult = access(cookiePair, R"({"viewOnly":true})");
    if (!(accessResult.status == 200 && JsonDoc::parse(accessResult.body)["viewOnly"].boolean()))
        std::fprintf(stderr, "access response: transport=%d status=%lu winHttpError=%lu body=%s\n",
                     int(accessResult.transportOk), static_cast<unsigned long>(accessResult.status),
                     static_cast<unsigned long>(accessResult.winHttpError), accessResult.body.c_str());
    CHECK(accessResult.status == 200 && JsonDoc::parse(accessResult.body)["viewOnly"].boolean());
    CHECK(directSession->viewOnly() && directSession->requestedViewOnly());
    { std::lock_guard lock(state.mutex); state.viewOnly = true; directSession->setAccess(true, true); }
    accessResult = access(cookiePair, R"({"viewOnly":false})");
    if (!(accessResult.status == 200 && JsonDoc::parse(accessResult.body)["viewOnly"].boolean()))
        std::fprintf(stderr, "access response: transport=%d status=%lu winHttpError=%lu body=%s\n",
                     int(accessResult.transportOk), static_cast<unsigned long>(accessResult.status),
                     static_cast<unsigned long>(accessResult.winHttpError), accessResult.body.c_str());
    CHECK(accessResult.status == 200 && JsonDoc::parse(accessResult.body)["viewOnly"].boolean());
    CHECK(directSession->viewOnly() && !directSession->requestedViewOnly());
    auto secondViewer = auth("Exact-Token_123"); CHECK(secondViewer.status == 200);
    const auto secondCookie = i18n::toUtf8(secondViewer.responseHeader);
    CHECK(access(secondCookie.substr(0, secondCookie.find(';')), R"({"viewOnly":false})").status == 403);
    CHECK(access(cookiePair, R"({"viewOnly":false})", L"/api/sharing").status == 403);
    CHECK(probe("tr_direct=Exact-Token_123").status == 401);
    { std::lock_guard lock(state.mutex); state.directCfg.token = "Changed-Token_123"; state.directCookies.clear(); }
    CHECK(probe(cookiePair).status == 401);
    { std::lock_guard lock(state.mutex); state.directCfg.enabled = false; }
    CHECK(auth("Changed-Token_123").status == 403);
    server.stop(); listener.join();
    state.sessions.clear(); directSession.reset();
    WSACleanup();
    std::puts("session access tests passed");
}
