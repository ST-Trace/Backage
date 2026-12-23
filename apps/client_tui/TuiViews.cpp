#include "TuiApplication.hpp"

#include <string>

#include "TuiHelpers.hpp"

namespace backage::tui {

ftxui::Element TuiApplication::Render() {
    ftxui::Element element = ftxui::text("");
    switch (static_cast<View>(view_)) {
        case View::Language:
            element = RenderLanguage();
            break;
        case View::Preset:
            element = RenderPreset();
            break;
        case View::Config:
            element = RenderConfig();
            break;
        case View::Import:
            element = RenderImport();
            break;
        case View::Main:
            element = RenderMain();
            break;
        case View::Online:
            element = RenderOnline();
            break;
        case View::LocalMenu:
            element = RenderLocalMenu();
            break;
        case View::LocalUsers:
            element = RenderLocalUsers();
            break;
        case View::PeerActions:
            element = RenderPeerActions();
            break;
        case View::AddPeer:
            element = RenderAddPeer();
            break;
        case View::FilePicker:
            element = RenderFilePicker();
            break;
        case View::IncomingFile:
            element = RenderIncomingFile();
            break;
        case View::IncomingDirectory:
            element = RenderIncomingDirectory();
            break;
    }

    // Force a dark, high-contrast theme.  Without this, a white terminal
    // background makes the default foreground and the selected border
    // invisible.
    return element | ftxui::color(ftxui::Color::White) |
           ftxui::bgcolor(ftxui::Color::Black);
}

ftxui::Element TuiApplication::RenderLanguage() {
    using namespace ftxui;
    return vbox({
               text("BackageClient") | bold | color(Color::Cyan) | center,
               text("选择语言 / Select language") | center,
               separator(),
               language_radio_->Render(),
               language_buttons_->Render() | center,
               separator(),
               text(status_) |
                   color(load_failed_ ? Color::Red : Color::Yellow) | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderPreset() {
    using namespace ftxui;
    return vbox({
               text("BackageClient") | bold | color(Color::Cyan) | center,
               text("选择配置方式") | center,
               separator(),
               default_button_->Render() | center,
               manual_button_->Render() | center,
               import_button_->Render() | center,
               separator(),
               text(status_) | color(Color::Yellow) | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderConfig() {
    using namespace ftxui;
    return vbox({
               text("配置") | bold | center,
               separator(),
               text("名字（最多 128 字节）"),
               name_input_->Render() | border,
               text("网络模式"),
               network_radio_->Render(),
               discovery_checkbox_->Render(),
               text("IPv6 订阅地址（4 位十六进制 x3）"),
               hbox({
                   text("ff02::"),
                   group1_input_->Render() | size(WIDTH, EQUAL, 7),
                   text(":"),
                   group2_input_->Render() | size(WIDTH, EQUAL, 7),
                   text(":"),
                   group3_input_->Render() | size(WIDTH, EQUAL, 7),
               }),
               text("默认项目地址"),
               project_input_->Render() | border,
               config_buttons_->Render() | center,
               separator(),
               text(status_) | color(Color::Yellow),
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderImport() {
    using namespace ftxui;
    return vbox({
               text("导入配置") | bold | center,
               separator(),
               text("输入另一个 BackageClient.sqlite3 路径"),
               import_input_->Render() | border,
               import_buttons_->Render() | center,
               separator(),
               text(status_) | color(Color::Yellow),
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderMain() {
    using namespace ftxui;
    const std::string mode =
        settings_.network_mode == client::NetworkMode::Ipv4 ? "IPv4"
                                                           : "IPv6";
    return vbox({
               text("BackageClient") | bold | color(Color::Cyan) | center,
               text("Backage Client") | dim | center,
               separator(),
               hbox({
                   text("IPv4: ") | bold,
                   text(ipv4_.address) | color(Color::Green),
               }),
               hbox({
                   text("IPv6: ") | bold,
                   text(ipv6_.address) | color(Color::Yellow),
               }),
               separator(),
               main_row1_->Render() | center,
               main_row2_->Render() | center,
               separator(),
               text("Name: " + settings_.display_name + "    IPMode: " + mode) |
                   center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderOnline() {
    using namespace ftxui;
    return vbox({
               text("在线功能") | bold | center,
               separator(),
               text("在线功能暂未实现") | center,
               separator(),
               online_back_button_->Render() | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderLocalMenu() {
    using namespace ftxui;
    return vbox({
               text("本地功能") | bold | center,
               separator(),
               search_local_button_->Render() | center,
               calculate_button_->Render() | center,
               local_back_button_->Render() | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderLocalUsers() {
    using namespace ftxui;
    return vbox({
               hbox({
                   scan_button_->Render() | flex,
                   text("本地用户") | bold | center | flex,
                   add_peer_button_->Render() | flex,
                   local_users_exit_button_->Render() | flex,
               }),
               separator(),
               peer_menu_->Render() | frame | size(HEIGHT, LESS_THAN, 10),
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderAddPeer() {
    using namespace ftxui;

    const auto table = [this](const std::string& title, client::PeerMode mode,
                              client::PeerFamily family) {
        return vbox({
                   text(title) | bold,
                   paragraph(ManualGroupText(mode, family)) |
                       size(HEIGHT, LESS_THAN, 4),
               }) |
               border;
    };

    return vbox({
               text("添加用户") | bold | center,
               separator(),
               text("现有列表") | bold,
               hbox({
                   table("匿名 IPv4", client::PeerMode::Anonymous,
                         client::PeerFamily::Ipv4) | flex,
                   table("匿名 IPv6", client::PeerMode::Anonymous,
                         client::PeerFamily::Ipv6) | flex,
               }),
               hbox({
                   table("实名 IPv4", client::PeerMode::RealName,
                         client::PeerFamily::Ipv4) | flex,
                   table("实名 IPv6", client::PeerMode::RealName,
                         client::PeerFamily::Ipv6) | flex,
               }),
               separator(),
               text("模式"),
               add_mode_radio_->Render(),
               text("地址族"),
               add_family_radio_->Render(),
               text("地址"),
               add_address_input_->Render() | border,
               text("实名名字（实名模式使用）"),
               add_name_input_->Render() | border,
               add_buttons_->Render() | center,
               separator(),
               text(status_) | color(Color::Yellow),
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderFilePicker() {
    using namespace ftxui;
    const std::string peer_name =
        transfer_peer_ ? transfer_peer_->name : "";
    const std::string title =
        file_action_ == FilePickerAction::ComputeInfo
            ? "计算文件/目录哈希"
            : file_action_ == FilePickerAction::SendDirectory
                  ? "发送目录给: " + peer_name
                  : "发送文件给: " + peer_name;
    return vbox({
               text(title) | bold | center,
               separator(),
               text("路径"),
               hbox({
                   file_path_input_->Render() | flex,
                   file_browse_button_->Render(),
               }),
               file_mode_radio_->Render(),
               separator(),
               file_suggestion_menu_->Render() | frame |
                   size(HEIGHT, LESS_THAN, 12),
               separator(),
               file_buttons_->Render() | center,
               text(status_) | color(Color::Yellow) | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderIncomingFile() {
    using namespace ftxui;
    if (!incoming_file_) {
        return vbox({
                   text("没有待接收的文件") | center,
                   incoming_buttons_->Render() | center,
               }) |
               border | center;
    }

    const auto& incoming = *incoming_file_;
    return vbox({
               text("是否同意接收文件？") | bold | center,
               separator(),
               text("来自用户: " + incoming.sender.name),
               text("IP: " + incoming.sender.ip),
               text("文件: " + incoming.name),
               text("大小: " + std::to_string(incoming.size) + " bytes"),
               text("默认接收目录: " + PathToUtf8(incoming_destination_)),
               separator(),
               incoming_buttons_->Render() | center,
               text(status_) | color(Color::Yellow) | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderIncomingDirectory() {
    using namespace ftxui;
    if (!incoming_directory_) {
        return vbox({
                   text("没有待接收的目录") | center,
                   incoming_directory_buttons_->Render() | center,
               }) |
               border | center;
    }

    const auto& incoming = *incoming_directory_;
    return vbox({
               text("是否同意接收目录？") | bold | center,
               separator(),
               text("来自用户: " + incoming.sender.name),
               text("IP: " + incoming.sender.ip),
               text("目录: " + incoming.name),
               text("文件数: " + std::to_string(incoming.file_count)),
               text("目录数: " + std::to_string(incoming.directory_count)),
               text("总大小: " + std::to_string(incoming.total_bytes) +
                    " bytes"),
               text("默认接收目录: " +
                    PathToUtf8(incoming_directory_destination_)),
               separator(),
               incoming_directory_buttons_->Render() | center,
               text(status_) | color(Color::Yellow) | center,
           }) |
           border | center;
}

ftxui::Element TuiApplication::RenderPeerActions() {
    using namespace ftxui;
    const std::string peer_name = selected_peer_ ? selected_peer_->name : "";
    const std::string peer_ip = selected_peer_ ? selected_peer_->ip : "";
    return vbox({
               text("用户: " + peer_name) | bold | center,
               text("IP: " + peer_ip) | center,
               separator(),
               send_file_button_->Render() | center,
               send_directory_button_->Render() | center,
               sync_project_button_->Render() | center,
               cancel_send_button_->Render() | center,
               peer_back_button_->Render() | center,
               separator(),
               text(status_) | color(Color::Yellow) | center,
           }) |
           border | center;
}

}  // namespace backage::tui
