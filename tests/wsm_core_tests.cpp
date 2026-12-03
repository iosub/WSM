#include "wsm/host_probe.hpp"
#include "wsm/protocol.hpp"
#include "wsm/compositor.hpp"
#include "wsm/services.hpp"
#include "wsm/app_registry.hpp"
#include "wsm/guest_bridge.hpp"
#include "wsm/shell_integration.hpp"
#include "wsm/qmp_unix.hpp"
#include "wsm/key_position.hpp"
#include "wsm/text_keys.hpp"
#include "wsm/disk_activity.hpp"

#include <winsock2.h>
#include <afunix.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

#define WSM_CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    std::cout << std::unitbuf;
    std::cout << "[test] 1. Protocol header validation...\n";
    wsm::proto::FrameHeader hdr{};
    hdr.channel = static_cast<uint16_t>(wsm::proto::Channel::Window);
    hdr.type = static_cast<uint16_t>(wsm::proto::MsgType::WindowFrame);
    hdr.payload_size = 1024;
    WSM_CHECK(wsm::proto::validate_header(hdr));
    hdr.payload_size = wsm::proto::WSM_MAX_PAYLOAD_SIZE + 1;
    WSM_CHECK(!wsm::proto::validate_header(hdr));

    std::cout << "[test] 2. WHPX live partition verification...\n";
    auto whpx = wsm::core::probe_whpx(true);
    WSM_CHECK(whpx.dll_present);
    WSM_CHECK(whpx.hypervisor_present);
    WSM_CHECK(whpx.partition_create_verified);

    std::cout << "[test] 3. Vulkan & discrete GPU verification...\n";
    auto gpu = wsm::core::probe_primary_gpu();
    WSM_CHECK(gpu.vulkan_supported);
    WSM_CHECK(gpu.dedicated_vram_bytes > 0);
    std::cout << "       GPU=" << gpu.name
              << " Vulkan=" << gpu.vulkan_api_major << "." << gpu.vulkan_api_minor << "." << gpu.vulkan_api_patch
              << " Win32ExtMem=" << gpu.ext_external_memory_win32 << "\n";

    std::cout << "[test] 4. SharedFolderManager path traversal security...\n";
    wsm::services::SharedFolderManager sfm;
    std::string err;
    WSM_CHECK(!sfm.add_mapping({"bad", "C:\\", "/Volumes/C", false}, err)); // Must block C:\ root
    WSM_CHECK(sfm.add_mapping({"shared", "F:\\WSM\\runtime\\shared", "/Volumes/WSM-Shared", false}, err));
    std::string resolved;
    WSM_CHECK(sfm.resolve_safe_host_path("shared", "docs/readme.txt", resolved));
    WSM_CHECK(!sfm.resolve_safe_host_path("shared", "../../Windows/System32", resolved)); // Must block traversal

    std::cout << "[test] 5. Mach-O x86_64 & ARM64 & Universal header parser...\n";
    std::filesystem::create_directories("F:\\WSM\\cache\\tmp");
    auto write_u32s = [](const std::string& p, const std::vector<uint32_t>& words) {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(words.data()), words.size() * sizeof(uint32_t));
    };
    write_u32s("F:\\WSM\\cache\\tmp\\test_x64.macho", {0xFEEDFACFu, 0x01000007u});
    write_u32s("F:\\WSM\\cache\\tmp\\test_arm64.macho", {0xFEEDFACFu, 0x0100000Cu});
    WSM_CHECK(wsm::runtime::inspect_macho_architecture("F:\\WSM\\cache\\tmp\\test_x64.macho") == wsm::runtime::BinaryArch::X86_64);
    WSM_CHECK(wsm::runtime::inspect_macho_architecture("F:\\WSM\\cache\\tmp\\test_arm64.macho") == wsm::runtime::BinaryArch::Arm64);

    std::cout << "[test] 6. VK -> macOS keycode translation...\n";
    WSM_CHECK(wsm::compositor::vk_to_mac_keycode('A') == 0x00);
    WSM_CHECK(wsm::compositor::vk_to_mac_keycode(VK_RETURN) == 0x24);
    WSM_CHECK(wsm::compositor::vk_to_mac_keycode(VK_LWIN) == 0x37);

    std::cout << "[test] 7. End-to-end GuestBridge -> DirectComposition TCP loopback...\n";
    {
        WSADATA wsa{};
        WSM_CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        WSM_CHECK(srv != INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(17445);
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        int opt = 1;
        setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
        WSM_CHECK(bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        WSM_CHECK(listen(srv, 1) == 0);

        wsm::compositor::RootlessCompositor comp;
        wsm::services::ClipboardBridge clip;
        wsm::services::WasapiAudioBridge audio;
        std::string comp_err;
        WSM_CHECK(comp.start({}, comp_err));

        wsm::runtime::GuestBridge bridge(comp, clip, audio);
        bridge.start("127.0.0.1", 17445);

        std::thread mock_guest([srv]() {
            SOCKET cli = accept(srv, nullptr, nullptr);
            if (cli == INVALID_SOCKET) return;

            const char* title = "Calculator (Loopback Test)";
            wsm::proto::WindowDescriptor desc{};
            desc.window_id = 4242;
            desc.pid = 777;
            desc.bounds = {100, 100, 320, 240};
            desc.visible = 1;
            desc.title_len = static_cast<uint16_t>(std::strlen(title));

            std::vector<uint8_t> wbuf(sizeof(desc) + desc.title_len);
            std::memcpy(wbuf.data(), &desc, sizeof(desc));
            std::memcpy(wbuf.data() + sizeof(desc), title, desc.title_len);

            wsm::proto::FrameHeader hdr{};
            hdr.channel = static_cast<uint16_t>(wsm::proto::Channel::Window);
            hdr.type = static_cast<uint16_t>(wsm::proto::MsgType::WindowCreated);
            hdr.payload_size = static_cast<uint32_t>(wbuf.size());
            send(cli, reinterpret_cast<const char*>(&hdr), sizeof(hdr), 0);
            send(cli, reinterpret_cast<const char*>(wbuf.data()), static_cast<int>(wbuf.size()), 0);

            Sleep(200);

            wsm::proto::WindowFrameHeader fh{};
            fh.window_id = 4242;
            fh.width = 320;
            fh.height = 240;
            fh.stride = 320 * 4;
            fh.pixel_format = 0;

            std::vector<uint8_t> fbuf(sizeof(fh) + fh.stride * fh.height, 0xCC);
            std::memcpy(fbuf.data(), &fh, sizeof(fh));

            hdr.type = static_cast<uint16_t>(wsm::proto::MsgType::WindowFrame);
            hdr.payload_size = static_cast<uint32_t>(fbuf.size());
            send(cli, reinterpret_cast<const char*>(&hdr), sizeof(hdr), 0);
            send(cli, reinterpret_cast<const char*>(fbuf.data()), static_cast<int>(fbuf.size()), 0);

            Sleep(300);
            closesocket(cli);
        });

        for (int i = 0; i < 60 && bridge.frames_received() < 2; ++i) Sleep(25);
        Sleep(150);
        auto wins = comp.list_windows();
        std::cout << "       frames_received=" << bridge.frames_received() << " wins=" << wins.size() << "\n";
        WSM_CHECK(wins.size() == 1);
        WSM_CHECK(wins[0].window_id == 4242);
        WSM_CHECK(wins[0].frames_presented >= 1);
        std::cout << "       Loopback window '" << wins[0].title << "' presented "
                  << wins[0].frames_presented << " hardware frame(s) over TCP!\n";

        bridge.stop();
        mock_guest.join();
        closesocket(srv);
        comp.destroy_window(4242);
        Sleep(50);
        comp.stop();
        WSACleanup();
    }

    std::cout << "[test] 8. Apple .icns -> Windows .ico converter...\n";
    {
        // Construct a minimal valid .icns containing an ic08 PNG chunk
        std::vector<uint8_t> icns = {
            'i','c','n','s', 0,0,0,32,
            'i','c','0','8', 0,0,0,24,
            0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A,
            0,0,0,0, 0,0,0,0
        };
        std::ofstream f("F:\\WSM\\cache\\tmp\\test.icns", std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(icns.data()), icns.size());
        f.close();
        WSM_CHECK(wsm::runtime::convert_icns_to_ico("F:\\WSM\\cache\\tmp\\test.icns", "F:\\WSM\\cache\\tmp\\test.ico"));
        WSM_CHECK(std::filesystem::file_size("F:\\WSM\\cache\\tmp\\test.ico") == 22 + 16);
    }

    std::cout << "[test] 9. QmpUnixClient ASCII typing & input-send-event reliability...\n";
    {
        wsm::core::QmpKeySpec spec{};
        WSM_CHECK(wsm::core::ascii_to_qmp_key('a', spec) && !spec.shift && std::strcmp(spec.qcode, "a") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key('G', spec) && spec.shift && std::strcmp(spec.qcode, "g") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key('(', spec) && spec.shift && std::strcmp(spec.qcode, "9") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key(')', spec) && spec.shift && std::strcmp(spec.qcode, "0") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key(':', spec) && spec.shift && std::strcmp(spec.qcode, "semicolon") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key(';', spec) && !spec.shift && std::strcmp(spec.qcode, "semicolon") == 0);
        WSM_CHECK(wsm::core::ascii_to_qmp_key('\n', spec) && !spec.shift && std::strcmp(spec.qcode, "ret") == 0);
        WSM_CHECK(!wsm::core::ascii_to_qmp_key('\x01', spec));

        WSADATA wsa{};
        WSM_CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        std::string sock_path = (std::filesystem::temp_directory_path() /
            ("wsm_qmp_test_" + std::to_string(GetCurrentProcessId()) + ".sock")).string();
        std::error_code ec;
        std::filesystem::remove(sock_path, ec);

        SOCKET srv = socket(AF_UNIX, SOCK_STREAM, 0);
        WSM_CHECK(srv != INVALID_SOCKET);
        SOCKADDR_UN addr{};
        addr.sun_family = AF_UNIX;
        WSM_CHECK(sock_path.size() < sizeof(addr.sun_path));
        std::memcpy(addr.sun_path, sock_path.c_str(), sock_path.size() + 1);
        WSM_CHECK(bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        WSM_CHECK(listen(srv, 4) == 0);

        std::vector<std::string> commands;
        std::thread mock_qmp([srv, &commands]() {
            auto read_line = [](SOCKET c, std::string& line) -> bool {
                line.clear();
                char ch = 0;
                while (recv(c, &ch, 1, 0) == 1) {
                    if (ch == '\n') return true;
                    if (ch != '\r') line.push_back(ch);
                }
                return false;
            };
            // Serve 2 connections: send_key_combo + type_ascii_text
            for (int conn_i = 0; conn_i < 2; ++conn_i) {
                SOCKET cli = accept(srv, nullptr, nullptr);
                if (cli == INVALID_SOCKET) break;
                const char* greet = "{\"QMP\":{\"version\":{\"qemu\":{\"micro\":0,\"minor\":2,\"major\":9}},\"capabilities\":[]}}\n";
                send(cli, greet, static_cast<int>(std::strlen(greet)), 0);
                std::string line;
                while (read_line(cli, line)) {
                    commands.push_back(line);
                    const char* ret = "{\"return\":{}}\n";
                    send(cli, ret, static_cast<int>(std::strlen(ret)), 0);
                }
                closesocket(cli);
            }
        });

        wsm::core::QmpUnixClient qmp(sock_path);
        WSM_CHECK(qmp.send_key_combo({"ctrl", "c"}, 0));

        const std::string disk_cmd =
            "if [ -d '/Volumes/Macintosh HD/Applications' ]; then true; else "
            "T=; for d in $(diskutil list internal physical | grep '^/dev/disk' | cut -d' ' -f1); do "
            "diskutil list $d | grep -qE 'OPENCORE|Installer|RECOVERY' || T=$d; done; "
            "[ -n \"$T\" ] && diskutil eraseDisk APFS 'Macintosh HD' GPT $T; fi\n";
        WSM_CHECK(qmp.type_ascii_text(disk_cmd, 0, 0));

        mock_qmp.join();
        closesocket(srv);
        std::filesystem::remove(sock_path, ec);
        WSACleanup();

        // Verify: only 2 qmp_capabilities handshakes (one for send_key_combo, one for whole type_ascii_text),
        // zero async send-key calls, and every key down has a matching up with shift left released.
        int caps_count = 0, send_key_count = 0;
        bool shift_down = false;
        std::map<std::string, int> key_balance;
        for (const auto& cmd : commands) {
            if (cmd.find("qmp_capabilities") != std::string::npos) ++caps_count;
            if (cmd.find("\"send-key\"") != std::string::npos) ++send_key_count;
            if (cmd.find("\"input-send-event\"") == std::string::npos) continue;
            // Ignore the initial all-modifiers release command (contains shift_r)
            if (cmd.find("\"shift_r\"") != std::string::npos) continue;
            size_t pos = 0;
            while ((pos = cmd.find("\"down\":", pos)) != std::string::npos) {
                bool down = (cmd.compare(pos + 7, 4, "true") == 0);
                size_t kpos = cmd.find("\"data\":\"", pos + 7);
                WSM_CHECK(kpos != std::string::npos);
                size_t kend = cmd.find('"', kpos + 8);
                std::string qcode = cmd.substr(kpos + 8, kend - (kpos + 8));
                key_balance[qcode] += (down ? 1 : -1);
                if (qcode == "shift") shift_down = down;
                WSM_CHECK(key_balance[qcode] >= 0 && key_balance[qcode] <= 1);
                pos = kend;
            }
        }
        WSM_CHECK(caps_count == 2);
        WSM_CHECK(send_key_count == 0);
        WSM_CHECK(!shift_down);
        for (const auto& kv : key_balance) {
            WSM_CHECK(kv.second == 0);
        }
    }

    std::cout << "[test] 10. Disk activity from QEMU's block counters...\n";
    {
        uint64_t io = 0;
        // Shape of a real QEMU reply: each device carries its parent's (zero) counters too.
        WSM_CHECK(wsm::core::sum_block_io_bytes(
            "{\"return\": [{\"device\": \"disk\", \"parent\": {\"stats\": {\"wr_bytes\": 0, \"rd_bytes\": 0}}, "
            "\"stats\": {\"wr_bytes\": 58610182144, \"rd_bytes\": 84462295552}}, "
            "{\"device\": \"installer\", \"stats\": {\"wr_bytes\":1, \"rd_bytes\":2}}]}", io));
        WSM_CHECK(io == 58610182144ull + 84462295552ull + 3);
        WSM_CHECK(!wsm::core::sum_block_io_bytes("{\"return\": []}", io));
        WSM_CHECK(!wsm::core::sum_block_io_bytes("{\"error\": {}}", io));

        const uint64_t MB = 1024ull * 1024;
        wsm::core::DiskActivity a;
        WSM_CHECK(a.observe(1000 * MB, 0));            // first sample: nothing to compare with
        WSM_CHECK(a.observe(1700 * MB, 20000));        // 35 MB/s
        WSM_CHECK(!a.observe(1701 * MB, 40000));       // idle guest
        WSM_CHECK(!a.observe(1730 * MB, 60000));       // 1.45 MB/s, still under the line
        WSM_CHECK(a.observe(1770 * MB, 80000));        // exactly 2 MB/s
        WSM_CHECK(a.observe(5 * MB, 100000));          // QEMU restarted: counters start over
        WSM_CHECK(!a.observe(5 * MB, 120000));
        WSM_CHECK(!a.observe(900 * MB, 120000));       // no time passed: no division by zero
    }

    std::cout << "[test] 11. Text input (VK_PACKET): characters to macOS key strokes...\n";
    {
        using wsm::core::text_strokes;
        auto is = [](const wsm::core::TextStroke& s, bool shift, bool option, const char* q) {
            return s.shift == shift && s.option == option && std::strcmp(s.qcode, q) == 0;
        };
        // Every printable ASCII character has exactly one stroke, without Option.
        for (char32_t c = 0x20; c < 0x7F; ++c) {
            auto s = text_strokes(c);
            WSM_CHECK(s.size() == 1 && !s[0].option && s[0].qcode);
        }
        WSM_CHECK(is(text_strokes(U'A')[0], true, false, "a"));
        WSM_CHECK(is(text_strokes(U'\r')[0], false, false, "ret"));
        auto n = text_strokes(0x00D1);                                  // N tilde: Option+N, Shift+N
        WSM_CHECK(n.size() == 2 && is(n[0], false, true, "n") && is(n[1], true, false, "n"));
        auto a = text_strokes(0x00E1);                                  // a acute: Option+E, A
        WSM_CHECK(a.size() == 2 && is(a[0], false, true, "e") && is(a[1], false, false, "a"));
        auto u = text_strokes(0x00FC);                                  // u diaeresis: Option+U, U
        WSM_CHECK(u.size() == 2 && is(u[0], false, true, "u") && is(u[1], false, false, "u"));
        WSM_CHECK(is(text_strokes(0x00BF)[0], true, true, "slash"));    // inverted ?
        WSM_CHECK(text_strokes(0x1F600).empty() && text_strokes(0x4E2D).empty() && text_strokes(0x01).empty());

        // Modifiers wrap the key and are always let go.
        auto ev = wsm::core::stroke_events({true, true, "slash"});
        WSM_CHECK(ev.size() == 6 && ev.front() == std::make_pair(std::string("alt"), true) &&
                  ev.back() == std::make_pair(std::string("alt"), false));
        std::map<std::string, int> held;
        for (auto& e : ev) held[e.first] += e.second ? 1 : -1;
        for (auto& h : held) WSM_CHECK(h.second == 0);
    }

    std::cout << "[test] 12. Sign keys go by their place, not by Windows' name...\n";
    {
        using wsm::core::is_sign_key;
        using wsm::core::sign_key_qcode;
        auto at = [](uint16_t scan, const char* q) { const char* r = sign_key_qcode(scan); return r && std::strcmp(r, q) == 0; };
        WSM_CHECK(is_sign_key(VK_OEM_3) && at(0x27, "semicolon"));     // Spanish n-tilde: VK_OEM_3, right of the L
        WSM_CHECK(at(0x29, "grave_accent"));                           // English `: VK_OEM_3, by the 1
        WSM_CHECK(is_sign_key(VK_OEM_2) && at(0x2B, "backslash") && at(0x35, "slash"));
        WSM_CHECK(is_sign_key(VK_OEM_102) && at(0x56, "less"));
        // Letters, digits and the rest keep going by name; extended and unknown places have no sign.
        for (uint32_t vk : {uint32_t('A'), uint32_t('0'), uint32_t(VK_RETURN), uint32_t(VK_DIVIDE), uint32_t(VK_SHIFT), uint32_t(VK_LEFT)})
            WSM_CHECK(!is_sign_key(vk));
        WSM_CHECK(!sign_key_qcode(0) && !sign_key_qcode(0xE035) && !sign_key_qcode(0x1E));
        WSM_CHECK(sizeof(wsm::proto::InputKeyEvent) == 24);            // what goes to the guest agent
    }

    std::cout << "[test] ALL 12 CORE & INTEGRATION TESTS PASSED!\n";
    return 0;
}
