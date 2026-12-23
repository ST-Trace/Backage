#include "TuiApplication.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <format>
#include <string>
#include <thread>
#include <utility>

#include <ftxui/component/component_options.hpp>

#include "TuiHelpers.hpp"
#include "backage/client/Paths.hpp"
#include "backage/net/Address.hpp"

namespace backage::tui {

TuiApplication::TuiApplication()
    : executable_directory_(client::GetExecutableDirectory()),
      logging_("BackageClientTui", executable_directory_ / "logs", false),
      database_path_(executable_directory_ / "BackageClient.sqlite3"),
      store_(database_path_),
      manual_store_(database_path_),
      task_store_(database_path_),
      screen_(ftxui::ScreenInteractive::TerminalOutput()) {
    auto loaded = store_.Load();
    if (loaded) {
        stored_settings_ = *loaded;
        status_ = stored_settings_ ? "配置已加载" : "首次启动，请选择语言";
    } else {
        load_failed_ = true;
        status_ = "配置加载失败: " + loaded.error();
    }

    settings_.project_directory = PathToUtf8(executable_directory_);
    if (stored_settings_) {
        settings_ = *stored_settings_;
        if (settings_.project_directory.empty()) {
            settings_.project_directory = PathToUtf8(executable_directory_);
        }
    } else {
        settings_ = client::MakeDefaultSettings(
            client::Language::SimplifiedChinese,
            PathToUtf8(executable_directory_));
    }

    configured_ = stored_settings_.has_value();
    view_ = configured_ ? static_cast<int>(View::Main)
                        : static_cast<int>(View::Language);

    const auto addresses = net::GetLocalAddresses();
    ipv4_ = SelectAddress(addresses, false, "127.0.0.1");
    ipv6_ = SelectAddress(addresses, true, "::1");

    languages_ = {"简体中文", "English"};
    network_modes_ = {"IPv6 (默认)", "IPv4"};
    peer_modes_ = {"匿名模式", "实名模式"};
    peer_families_ = {"IPv4", "IPv6"};
    file_modes_ = {"文件", "文件夹"};
    LoadManualPeers();
    LoadForm();
}

TuiApplication::~TuiApplication() {
    StopHandshakes();
    StopTransferServer();
    if (send_thread_.joinable()) {
        send_thread_.request_stop();
        send_thread_.join();
    }
    if (directory_send_thread_.joinable()) {
        directory_send_thread_.request_stop();
        directory_send_thread_.join();
    }
    if (compute_thread_.joinable()) {
        compute_thread_.join();
    }
    discovery_.Stop();
}

int TuiApplication::Run() {
    BuildUi();

    discovery_.SetUpdateCallback([this] {
        screen_.Post([this] {
            RefreshPeerList();
            screen_.PostEvent(ftxui::Event::Custom);
        });
    });

    if (configured_) {
        StartDiscovery();
    }
    StartTransferServer();

    screen_.Loop(renderer_);
    if (send_thread_.joinable()) {
        send_thread_.request_stop();
        send_thread_.join();
    }
    if (directory_send_thread_.joinable()) {
        directory_send_thread_.request_stop();
        directory_send_thread_.join();
    }
    if (compute_thread_.joinable()) {
        compute_thread_.join();
    }
    StopTransferServer();
    StopHandshakes();
    discovery_.Stop();
    return 0;
}

void TuiApplication::BuildUi() {
    using namespace ftxui;

    language_radio_ = Radiobox(&languages_, &language_index_);
    language_button_ = Button("继续", [this] {
        settings_ = client::MakeDefaultSettings(
            SelectedLanguage(), PathToUtf8(executable_directory_));
        LoadForm();
        view_ = static_cast<int>(View::Preset);
        status_ = "选择配置方式";
    });
    language_buttons_ = Container::Horizontal({language_button_});
    language_container_ =
        Container::Vertical({language_radio_, language_buttons_});

    default_button_ = Button("默认配置", [this] {
        settings_ = client::MakeDefaultSettings(
            settings_.language, PathToUtf8(executable_directory_));
        LoadForm();
        if (CommitSettings()) {
            view_ = static_cast<int>(View::Main);
        }
    });
    manual_button_ = Button("手动配置", [this] {
        config_first_run_ = true;
        LoadForm();
        view_ = static_cast<int>(View::Config);
        status_ = "手动配置";
    });
    import_button_ = Button("导入配置", [this] {
        view_ = static_cast<int>(View::Import);
        status_ = "输入要导入的配置数据库路径";
    });
    preset_container_ =
        Container::Vertical({default_button_, manual_button_, import_button_});

    name_input_ = Input(&display_name_, "名字 / Name");
    network_radio_ = Radiobox(&network_modes_, &network_mode_index_);
    discovery_checkbox_ =
        Checkbox("启用本地网络发现", &discovery_enabled_);
    group1_input_ = Input(&group_parts_[0], "3c5f");
    group2_input_ = Input(&group_parts_[1], "b27a");
    group3_input_ = Input(&group_parts_[2], "85ad");
    project_input_ = Input(&project_directory_, "项目目录");

    config_save_button_ = Button("保存", [this] {
        if (CommitSettings()) {
            view_ = static_cast<int>(View::Main);
        }
    });
    config_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(config_first_run_ ? View::Preset
                                                  : View::Main);
    });
    config_buttons_ =
        Container::Horizontal({config_save_button_, config_back_button_});
    config_container_ = Container::Vertical({
        name_input_,
        network_radio_,
        discovery_checkbox_,
        group1_input_,
        group2_input_,
        group3_input_,
        project_input_,
        config_buttons_,
    });

    import_input_ = Input(&import_path_, "配置数据库路径");
    import_do_button_ = Button("导入", [this] {
        if (!std::filesystem::is_regular_file(import_path_)) {
            status_ = "导入失败: 文件不存在";
            return;
        }

        client::SettingsStore source(import_path_);
        auto imported = source.Load();
        if (!imported || !*imported) {
            status_ = "导入失败: 没有找到配置";
            return;
        }

        settings_ = **imported;
        if (settings_.project_directory.empty()) {
            settings_.project_directory = PathToUtf8(executable_directory_);
        }
        auto saved = store_.Save(settings_);
        if (!saved) {
            status_ = "导入保存失败: " + saved.error();
            return;
        }

        configured_ = true;
        LoadForm();
        StartDiscovery();
        view_ = static_cast<int>(View::Main);
        status_ = "配置已导入";
    });
    import_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(View::Preset);
    });
    import_buttons_ =
        Container::Horizontal({import_do_button_, import_back_button_});
    import_container_ = Container::Vertical({import_input_, import_buttons_});

    online_button_ = Button("在线功能", [this] {
        view_ = static_cast<int>(View::Online);
    });
    local_button_ = Button("本地功能", [this] {
        view_ = static_cast<int>(View::LocalMenu);
    });
    settings_button_ = Button("设置", [this] {
        config_first_run_ = false;
        status_.clear();
        LoadForm();
        view_ = static_cast<int>(View::Config);
    });
    exit_button_ = Button("退出", screen_.ExitLoopClosure());
    main_row1_ = Container::Horizontal({online_button_, local_button_});
    main_row2_ = Container::Horizontal({settings_button_, exit_button_});
    main_container_ = Container::Vertical({main_row1_, main_row2_});

    online_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(View::Main);
    });
    online_container_ = Container::Vertical({online_back_button_});

    search_local_button_ = Button("查找本地用户", [this] {
        view_ = static_cast<int>(View::LocalUsers);
        StartScan();
    });
    calculate_button_ = Button("计算文件/目录哈希", [this] {
        StartFilePicker(FilePickerAction::ComputeInfo, FilePickerKind::Any);
    });
    local_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(View::Main);
    });
    local_menu_container_ = Container::Vertical(
        {search_local_button_, calculate_button_, local_back_button_});

    ftxui::MenuOption peer_option = ftxui::MenuOption::Vertical();
    peer_option.underline.enabled = false;
    peer_option.focused_entry = &peer_focused_entry_;
    peer_option.entries_option.transform =
        [](const ftxui::EntryState& state) {
            const bool placeholder = state.label == "---NULL---";
            std::string label;
            if (placeholder) {
                label = state.label;
            } else {
                label = (state.active ? "> " : "  ") + state.label;
            }
            ftxui::Element element = ftxui::text(label);
            if (state.focused) {
                // Match Button's focused style: invert foreground/background.
                element = element | ftxui::inverted;
            }
            if (state.active) {
                element = element | ftxui::bold;
            }
            return element;
        };
    peer_option.on_enter = [this] { OpenSelectedPeer(); };
    peer_menu_ = Menu(&peer_names_, &peer_index_, peer_option);
    scan_button_ = Button("扫描", [this] { StartScan(); });
    add_peer_button_ = Button("添加", [this] {
        status_.clear();
        view_ = static_cast<int>(View::AddPeer);
    });
    local_users_exit_button_ = Button("退出", [this] {
        view_ = static_cast<int>(View::Main);
    });
    local_users_controls_ = Container::Horizontal(
        {scan_button_, add_peer_button_, local_users_exit_button_});
    auto local_users_body =
        Container::Vertical({local_users_controls_, peer_menu_});
    local_users_container_ = CatchEvent(
        local_users_body, [this](const ftxui::Event& event) {
            if (!peer_menu_->Focused()) {
                if (event == ftxui::Event::ArrowDown) {
                    peer_index_ = 0;
                    peer_focused_entry_ = peer_index_;
                    peer_menu_->TakeFocus();
                    return true;
                }
                if (event == ftxui::Event::ArrowUp) {
                    peer_index_ = static_cast<int>(peer_names_.size()) - 1;
                    if (peer_index_ < 0) {
                        peer_index_ = 0;
                    }
                    peer_focused_entry_ = peer_index_;
                    peer_menu_->TakeFocus();
                    return true;
                }
            }
            if (peer_menu_->Focused() && event == ftxui::Event::ArrowUp &&
                peer_index_ == 0) {
                scan_button_->TakeFocus();
                return true;
            }
            if (peer_menu_->Focused() && event == ftxui::Event::ArrowDown &&
                !peer_names_.empty() &&
                peer_index_ == static_cast<int>(peer_names_.size()) - 1) {
                scan_button_->TakeFocus();
                return true;
            }
            return false;
        });

    add_mode_radio_ = Radiobox(&peer_modes_, &add_mode_index_);
    add_family_radio_ = Radiobox(&peer_families_, &add_family_index_);
    add_address_input_ = Input(&add_address_, "地址");
    add_name_input_ = Input(&add_name_, "实名");
    add_commit_button_ = Button("添加", [this] { AddManualPeer(); });
    add_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(View::LocalUsers);
        StartScan();
    });
    add_buttons_ =
        Container::Horizontal({add_commit_button_, add_back_button_});
    add_container_ = Container::Vertical({
        add_mode_radio_,
        add_family_radio_,
        add_address_input_,
        add_name_input_,
        add_buttons_,
    });

    ftxui::InputOption file_path_option = ftxui::InputOption::Default();
    file_path_option.on_change = [this] { RefreshFileSuggestions(); };
    file_path_option.on_enter = [this] { CompleteFileSelection(); };
    file_path_input_ =
        Input(&file_path_, "输入文件路径", file_path_option);
    file_browse_button_ = Button("...", [this] {
        std::error_code error;
        auto directory = PathFromUtf8(file_path_);
        if (file_path_.empty()) {
            directory = file_picker_directory_;
        } else if (!std::filesystem::is_directory(directory, error)) {
            directory = directory.parent_path();
            if (directory.empty()) {
                directory = file_picker_directory_;
            }
        }
        file_picker_directory_ = directory;
        file_path_ = PathToUtf8(directory);
        RefreshFileSuggestions();
    });
    file_mode_radio_ = Radiobox(&file_modes_, &file_mode_index_);
    ftxui::MenuOption file_option = ftxui::MenuOption::Vertical();
    file_option.underline.enabled = false;
    file_option.entries_option.transform =
        [this](const ftxui::EntryState& state) {
            const bool is_directory =
                state.index >= 0 &&
                state.index <
                    static_cast<int>(file_suggestion_directories_.size()) &&
                file_suggestion_directories_[state.index];
            ftxui::Element element =
                ftxui::text(state.label) |
                ftxui::color(is_directory ? ftxui::Color::Yellow
                                          : ftxui::Color::White);
            if (state.focused) {
                element = element | ftxui::inverted;
            }
            return element;
        };
    file_option.on_enter = [this] { OpenFileSuggestion(); };
    file_suggestion_menu_ =
        Menu(&file_suggestions_, &file_suggestion_index_, file_option);
    file_select_button_ = Button("选择", [this] { CompleteFileSelection(); });
    file_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(file_action_ == FilePickerAction::ComputeInfo
                                     ? View::LocalMenu
                                     : View::PeerActions);
    });
    file_buttons_ =
        Container::Horizontal({file_select_button_, file_back_button_});
    auto file_path_row = Container::Horizontal(
        {file_path_input_, file_browse_button_});
    file_container_ = Container::Vertical({
        file_path_row,
        file_mode_radio_,
        file_suggestion_menu_,
        file_buttons_,
    });
    file_container_ = CatchEvent(
        file_container_, [this](const ftxui::Event& event) {
            if (event == ftxui::Event::ArrowDown &&
                file_path_input_->Focused()) {
                file_suggestion_menu_->TakeFocus();
                return true;
            }
            if (event == ftxui::Event::ArrowUp &&
                file_suggestion_menu_->Focused() &&
                file_suggestion_index_ == 0) {
                file_path_input_->TakeFocus();
                return true;
            }
            if (event == ftxui::Event::Backspace &&
                file_suggestion_menu_->Focused() &&
                file_picker_directory_.has_parent_path() &&
                file_picker_directory_ !=
                    file_picker_directory_.root_path()) {
                file_picker_directory_ =
                    file_picker_directory_.parent_path();
                file_path_ = PathToUtf8(file_picker_directory_);
                RefreshFileSuggestions();
                return true;
            }
            return false;
        });

    incoming_accept_button_ =
        Button("同意", [this] { ResolveIncomingFile(true); });
    incoming_reject_button_ =
        Button("拒绝", [this] { ResolveIncomingFile(false); });
    incoming_buttons_ = Container::Horizontal(
        {incoming_accept_button_, incoming_reject_button_});
    incoming_container_ = Container::Vertical({incoming_buttons_});
    incoming_directory_accept_button_ =
        Button("同意", [this] { ResolveIncomingDirectory(true); });
    incoming_directory_reject_button_ =
        Button("拒绝", [this] { ResolveIncomingDirectory(false); });
    incoming_directory_buttons_ = Container::Horizontal(
        {incoming_directory_accept_button_,
         incoming_directory_reject_button_});
    incoming_directory_container_ =
        Container::Vertical({incoming_directory_buttons_});

    send_file_button_ = Button("发送文件", [this] {
        StartFilePicker(FilePickerAction::Send, FilePickerKind::File);
    });
    send_directory_button_ = Button("发送目录", [this] {
        StartFilePicker(FilePickerAction::SendDirectory,
                        FilePickerKind::Directory);
    });
    sync_project_button_ = Button("请求同步项目", [this] {
        status_ = "请求同步项目暂未实现";
    });
    cancel_send_button_ = Button("取消发送", [this] {
        if (send_thread_.joinable()) {
            send_thread_.request_stop();
            status_ = "正在取消发送...";
        } else if (directory_send_thread_.joinable()) {
            directory_send_thread_.request_stop();
            status_ = "正在取消目录发送...";
        } else {
            status_ = "当前没有发送任务";
        }
    });
    peer_back_button_ = Button("返回", [this] {
        view_ = static_cast<int>(View::LocalUsers);
    });
    peer_actions_container_ = Container::Vertical(
        {send_file_button_, send_directory_button_, sync_project_button_,
         cancel_send_button_, peer_back_button_});

    tabs_ = Container::Tab(
        {
            language_container_,
            preset_container_,
            config_container_,
            import_container_,
            main_container_,
            online_container_,
            local_menu_container_,
            local_users_container_,
            peer_actions_container_,
            add_container_,
            file_container_,
            incoming_container_,
            incoming_directory_container_,
        },
        &view_);

    renderer_ = Renderer(tabs_, [this] { return Render(); });
}

void TuiApplication::LoadForm() {
    display_name_ = settings_.display_name;
    language_index_ =
        settings_.language == client::Language::English ? 1 : 0;
    network_mode_index_ =
        settings_.network_mode == client::NetworkMode::Ipv4 ? 1 : 0;
    discovery_enabled_ = settings_.local_discovery_enabled;
    group_parts_ = SplitIpv6Group(settings_.ipv6_group);
    project_directory_ = settings_.project_directory;
}

client::AppSettings TuiApplication::ApplyForm() const {
    return client::AppSettings{
        display_name_,
        SelectedNetworkMode(),
        SelectedLanguage(),
        discovery_enabled_,
        JoinIpv6Group(group_parts_),
        project_directory_.empty() ? PathToUtf8(executable_directory_)
                                   : project_directory_,
    };
}

bool TuiApplication::CommitSettings() {
    auto candidate = ApplyForm();
    if (candidate.display_name.empty()) {
        candidate.display_name =
            client::DefaultDisplayName(candidate.language);
    }
    if (candidate.display_name.size() > client::kMaxDisplayNameBytes) {
        status_ = "Save failed: name exceeds 128 bytes";
        return false;
    }
    if (candidate.local_discovery_enabled) {
        for (const auto& part : group_parts_) {
            if (!IsHexGroup(part)) {
                status_ = "Save failed: each IPv6 group must be 4 hex digits";
                return false;
            }
        }
    }

    auto saved = store_.Save(candidate);
    if (!saved) {
        status_ = "Save failed: " + saved.error();
        return false;
    }

    const bool discovery_changed =
        settings_.display_name != candidate.display_name ||
        settings_.local_discovery_enabled !=
            candidate.local_discovery_enabled ||
        settings_.ipv6_group != candidate.ipv6_group;

    settings_ = candidate;
    configured_ = true;
    LoadForm();
    StopTransferServer();
    StartTransferServer();
    if (!discovery_.IsRunning() || discovery_changed) {
        StartDiscovery();
    } else {
        discovery_status_ = "本地发现保持运行";
    }
    status_ = "已保存到 " + PathToUtf8(database_path_.filename());
    if (!discovery_status_.empty()) {
        status_ += "；" + discovery_status_;
    }
    return true;
}

void TuiApplication::StartDiscovery() {
    discovery_.Stop();
    discovery_status_.clear();
    if (!settings_.local_discovery_enabled) {
        discovery_status_ = "本地发现已关闭";
        return;
    }

    discovery::DiscoveryOptions options;
    options.ipv6 = settings_.network_mode == client::NetworkMode::Ipv6;
    options.ipv6_group = settings_.ipv6_group;
    options.display_name = settings_.display_name;
    options.local_ip = options.ipv6 ? ipv6_.address : ipv4_.address;
    options.local_ipv4 = ipv4_.address;
    options.local_ipv6 = ipv6_.address;
    options.ipv6_interface_index = ipv6_.interface_index;

    auto started = discovery_.Start(options);
    if (!started) {
        discovery_status_ = "本地发现启动失败: " + started.error();
        status_ = discovery_status_;
    } else {
        discovery_status_ = "本地发现已启动";
    }
}

void TuiApplication::RefreshPeerList() {
    peers_ = discovery_.Peers();
    peer_rows_.clear();

    for (const auto& peer : peers_) {
        PeerRow row;
        row.label = "+++ " + peer.name + "  [" + peer.ip + "]";
        row.name = peer.name;
        row.address = peer.ip;
        row.ipv6 = peer.ipv6;
        row.interface_index = peer.interface_index;
        row.online = true;
        peer_rows_.push_back(std::move(row));
    }

    for (const auto& peer : manual_peers_) {
        const auto state_it = manual_states_.find(peer.id);
        const PeerCheckState state =
            state_it != manual_states_.end() ? state_it->second.state
                                             : PeerCheckState::Unknown;

        PeerRow row;
        row.manual_id = peer.id;
        row.address = peer.address;
        row.ipv6 = peer.family == client::PeerFamily::Ipv6;
        switch (state) {
            case PeerCheckState::Online:
                row.online = true;
                row.name = state_it->second.responder_name.empty()
                               ? peer.name
                               : state_it->second.responder_name;
                row.label = "+++ " + row.name + "  [" + peer.address + "]";
                break;
            case PeerCheckState::NameMismatch:
                row.name = peer.name;
                row.label = "xxx " + peer.address;
                break;
            case PeerCheckState::NotFound:
            case PeerCheckState::Error:
                row.label = "--- " + peer.address;
                break;
            case PeerCheckState::Checking:
            case PeerCheckState::Unknown:
                row.label = "... " + peer.address;
                break;
        }
        peer_rows_.push_back(std::move(row));
    }

    peer_names_.clear();
    for (const auto& row : peer_rows_) {
        peer_names_.push_back(row.label);
    }
    if (peer_names_.empty()) {
        peer_names_.push_back("---NULL---");
        PeerRow null_row;
        null_row.label = "---NULL---";
        null_row.null_row = true;
        peer_rows_.push_back(std::move(null_row));
    }

    if (peer_index_ >= static_cast<int>(peer_names_.size())) {
        peer_index_ = static_cast<int>(peer_names_.size()) - 1;
    }
    if (peer_index_ < 0) {
        peer_index_ = 0;
    }
    peer_focused_entry_ = peer_index_;
}

void TuiApplication::LoadManualPeers() {
    auto loaded = manual_store_.Load();
    if (!loaded) {
        status_ = "加载用户列表失败: " + loaded.error();
        return;
    }
    manual_peers_ = std::move(*loaded);
    manual_states_.clear();
    for (const auto& peer : manual_peers_) {
        manual_states_[peer.id] = ManualState{};
    }
}

void TuiApplication::StartScan() {
    RefreshPeerList();
    auto refreshed = discovery_.Refresh();
    status_ = refreshed ? "扫描中" : "本地发现未启用: " + refreshed.error();
    StartHandshakes();
}

void TuiApplication::StartHandshakes() {
    StopHandshakes();
    if (manual_peers_.empty()) {
        return;
    }

    for (const auto& peer : manual_peers_) {
        manual_states_[peer.id] = ManualState{PeerCheckState::Checking, {}};
    }
    RefreshPeerList();

    const auto peers = manual_peers_;
    const auto ipv4 = ipv4_;
    const auto ipv6 = ipv6_;
    const auto display_name = settings_.display_name;

    handshake_thread_ = std::jthread(
        [this, peers, ipv4, ipv6, display_name](
            std::stop_token stop_token) {
            for (const auto& peer : peers) {
                if (stop_token.stop_requested()) {
                    return;
                }

                discovery::HandshakeTarget target;
                target.ipv6 = peer.family == client::PeerFamily::Ipv6;
                target.address = peer.address;
                target.expected_name = peer.name;
                target.local_name = display_name;
                target.local_address =
                    target.ipv6 ? ipv6.address : ipv4.address;
                target.interface_index = ipv6.interface_index;
                target.port = discovery::kDefaultDiscoveryPort;

                const auto result = discovery::HandshakeClient::Probe(
                    target,
                    peer.mode == client::PeerMode::RealName
                        ? discovery::HandshakeMode::RealName
                        : discovery::HandshakeMode::Anonymous);

                if (stop_token.stop_requested()) {
                    return;
                }

                PeerCheckState state = PeerCheckState::Error;
                switch (result.status) {
                    case discovery::HandshakeStatus::Online:
                        state = PeerCheckState::Online;
                        break;
                    case discovery::HandshakeStatus::NameMismatch:
                        state = PeerCheckState::NameMismatch;
                        break;
                    case discovery::HandshakeStatus::NotFound:
                        state = PeerCheckState::NotFound;
                        break;
                    case discovery::HandshakeStatus::Error:
                        state = PeerCheckState::Error;
                        break;
                }

                screen_.Post([this, peer, state, name = result.responder_name] {
                    manual_states_[peer.id] = ManualState{state, name};
                    RefreshPeerList();
                    screen_.PostEvent(ftxui::Event::Custom);
                });
            }
        });
}

void TuiApplication::StopHandshakes() {
    if (handshake_thread_.joinable()) {
        handshake_thread_.request_stop();
        handshake_thread_.join();
    }
}

void TuiApplication::OpenSelectedPeer() {
    if (peer_index_ < 0 ||
        peer_index_ >= static_cast<int>(peer_rows_.size())) {
        return;
    }
    const auto& row = peer_rows_[static_cast<std::size_t>(peer_index_)];
    if (!row.online || row.null_row) {
        return;
    }

    selected_peer_ = discovery::DiscoveryPeer{
        .id = row.manual_id != 0 ? "manual-" + std::to_string(row.manual_id)
                                 : row.name + "|" + row.address,
        .name = row.name.empty() ? row.address : row.name,
        .ip = row.address,
        .ipv6 = row.ipv6,
        .interface_index = row.interface_index,
    };
    view_ = static_cast<int>(View::PeerActions);
    status_ = "选择操作";
}

void TuiApplication::AddManualPeer() {
    if (add_address_.empty()) {
        status_ = "地址不能为空";
        return;
    }

    client::ManualPeer peer;
    peer.mode = add_mode_index_ == 0 ? client::PeerMode::Anonymous
                                     : client::PeerMode::RealName;
    peer.family = add_family_index_ == 0 ? client::PeerFamily::Ipv4
                                         : client::PeerFamily::Ipv6;
    peer.address = add_address_;
    peer.name = peer.mode == client::PeerMode::RealName ? add_name_ : "";

    auto added = manual_store_.Add(peer);
    if (!added) {
        status_ = "添加失败: " + added.error();
        return;
    }

    add_address_.clear();
    add_name_.clear();
    LoadManualPeers();
    RefreshPeerList();
    StartHandshakes();
    status_ = "已添加用户";
}

void TuiApplication::StartFilePicker(FilePickerAction action,
                                     FilePickerKind kind) {
    file_action_ = action;
    file_kind_ = kind;
    if (action == FilePickerAction::Send ||
        action == FilePickerAction::SendDirectory) {
        if (!selected_peer_) {
            status_ = "请先选择一个用户";
            return;
        }
        transfer_peer_ = selected_peer_;
    } else {
        transfer_peer_.reset();
    }

    std::error_code error;
    auto directory = std::filesystem::current_path(error);
    if (error) {
        directory = executable_directory_;
    }
    file_picker_directory_ = directory;
    file_path_ = action == FilePickerAction::SendDirectory
                     ? PathToUtf8(directory)
                     : std::string{};
    file_mode_index_ = action == FilePickerAction::SendDirectory ? 1 : 0;
    RefreshFileSuggestions();
    view_ = static_cast<int>(View::FilePicker);
}

void TuiApplication::RefreshFileSuggestions() {
    file_suggestions_.clear();
    file_suggestion_paths_.clear();
    file_suggestion_directories_.clear();
    file_suggestion_index_ = 0;

    std::error_code error;
    std::filesystem::path input = PathFromUtf8(file_path_);
    std::filesystem::path directory;
    std::string prefix;

    if (file_path_.empty()) {
        directory = file_picker_directory_;
    } else if (std::filesystem::is_directory(input, error)) {
        directory = input;
    } else {
        directory = input.parent_path();
        prefix = PathToUtf8(input.filename());
    }
    if (directory.empty()) {
        directory = file_picker_directory_;
    }
    if (directory.empty()) {
        directory = executable_directory_;
    }
    file_picker_directory_ = directory;

    std::string lower_prefix = prefix;
    std::transform(lower_prefix.begin(), lower_prefix.end(),
                   lower_prefix.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });

    std::vector<std::string> names;
    std::vector<std::filesystem::path> paths;
    std::vector<bool> directories;

    const auto add_entry = [&](const std::filesystem::path& path,
                               const std::string& name, bool is_directory) {
        std::string lower_name = name;
        std::transform(lower_name.begin(), lower_name.end(),
                       lower_name.begin(),
                       [](unsigned char ch) {
                           return static_cast<char>(std::tolower(ch));
                       });
        if (!lower_prefix.empty() &&
            lower_name.rfind(lower_prefix, 0) != 0) {
            return;
        }
        names.push_back(name + (is_directory ? "/" : ""));
        paths.push_back(path);
        directories.push_back(is_directory);
    };

    if (directory.has_parent_path() && directory != directory.root_path()) {
        add_entry(directory.parent_path(), "..", true);
    }

    std::filesystem::directory_iterator iterator(directory, error);
    if (!error) {
        for (const auto& entry : iterator) {
            const auto name = PathToUtf8(entry.path().filename());
            add_entry(entry.path(), name, entry.is_directory(error));
        }
    }

    // Directories first, then files, each case-insensitively sorted.
    std::vector<std::size_t> order(names.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&](std::size_t left,
                                              std::size_t right) {
        if (directories[left] != directories[right]) {
            return directories[left] > directories[right];
        }
        return names[left] < names[right];
    });

    for (const auto index : order) {
        file_suggestions_.push_back(names[index]);
        file_suggestion_paths_.push_back(PathToUtf8(paths[index]));
        file_suggestion_directories_.push_back(directories[index]);
    }
}

void TuiApplication::OpenFileSuggestion() {
    if (file_suggestion_index_ < 0 ||
        file_suggestion_index_ >=
            static_cast<int>(file_suggestion_paths_.size())) {
        return;
    }
    const auto index = static_cast<std::size_t>(file_suggestion_index_);
    const auto path = PathFromUtf8(file_suggestion_paths_[index]);
    if (file_suggestion_directories_[index]) {
        file_picker_directory_ = path;
        file_path_ = PathToUtf8(path);
        RefreshFileSuggestions();
        return;
    }
    file_path_ = PathToUtf8(path);
    CompleteFileSelection();
}

void TuiApplication::CompleteFileSelection() {
    std::error_code error;
    const std::filesystem::path path = PathFromUtf8(file_path_);

    if (file_action_ == FilePickerAction::SendDirectory) {
        if (std::filesystem::is_directory(path, error)) {
            StartDirectorySend();
        } else {
            status_ = "请选择一个存在的目录";
        }
        return;
    }

    if (file_action_ == FilePickerAction::ComputeInfo) {
        if (std::filesystem::is_directory(path, error)) {
            StartDirectoryHashCalculation();
        } else if (std::filesystem::is_regular_file(path, error)) {
            StartFileInfoCalculation();
        } else {
            status_ = "请选择一个存在的文件或目录";
        }
        return;
    }

    if (std::filesystem::is_directory(path, error)) {
        file_picker_directory_ = path;
        file_path_ = PathToUtf8(path);
        RefreshFileSuggestions();
        return;
    }
    if (!std::filesystem::is_regular_file(path, error)) {
        status_ = "请选择一个存在的文件";
        return;
    }

    StartFileSend();
}

void TuiApplication::StartFileInfoCalculation() {
    std::error_code error;
    const std::filesystem::path file = PathFromUtf8(file_path_);
    if (!std::filesystem::is_regular_file(file, error)) {
        status_ = "文件不存在";
        return;
    }

    if (compute_thread_.joinable()) {
        compute_thread_.join();
    }

    status_ = "正在计算 BLAKE3 ...";
    screen_.PostEvent(ftxui::Event::Custom);
    compute_thread_ = std::jthread([this, file](std::stop_token token) {
        const auto result = transfer::FileTransferClient::WriteLocalInfo(file);
        if (token.stop_requested()) {
            return;
        }
        screen_.Post([this, result, file] {
            if (result) {
                status_ = "计算完成: " + PathToUtf8(file) + ".info";
            } else {
                status_ = "计算失败: " + result.error();
            }
            screen_.PostEvent(ftxui::Event::Custom);
        });
    });
}

void TuiApplication::StartDirectoryHashCalculation() {
    std::error_code error;
    const std::filesystem::path directory = PathFromUtf8(file_path_);
    if (!std::filesystem::is_directory(directory, error)) {
        status_ = "目录不存在";
        return;
    }

    if (compute_thread_.joinable()) {
        compute_thread_.join();
    }

    status_ = "正在递归计算目录 BLAKE3 ...";
    screen_.PostEvent(ftxui::Event::Custom);
    compute_thread_ = std::jthread([this, directory](std::stop_token token) {
        const auto result =
            transfer::WriteDirectoryHashReport(directory);
        if (token.stop_requested()) {
            return;
        }
        screen_.Post([this, result, directory] {
            if (result) {
                status_ = "目录计算完成: " + PathToUtf8(result->hash_file);
            } else {
                status_ = "目录计算失败: " + result.error();
            }
            screen_.PostEvent(ftxui::Event::Custom);
        });
    });
}

void TuiApplication::StartFileSend() {
    if (!transfer_peer_) {
        status_ = "未选择目标用户";
        return;
    }
    std::error_code error;
    const std::filesystem::path file = PathFromUtf8(file_path_);
    if (!std::filesystem::is_regular_file(file, error)) {
        status_ = "文件不存在";
        return;
    }

    if (send_thread_.joinable()) {
        send_thread_.request_stop();
        send_thread_.join();
    }

    transfer::Identity self;
    self.node_id = settings_.display_name + "|" + ipv4_.address;
    self.name = settings_.display_name;
    self.ip = ipv4_.address;
#if defined(_WIN32)
    self.platform = "Windows";
#else
    self.platform = "Linux";
#endif

    const auto host = transfer_peer_->ip;
    const auto peer_name = transfer_peer_->name;
    const auto interface_index = transfer_peer_->interface_index;
    const auto peer_id = transfer_peer_->id;
    client::TransferTask task;
    task.type = client::TransferTaskType::FileSend;
    task.status = client::TransferTaskStatus::Pending;
    task.initiator = client::TransferTaskInitiator::Local;
    task.peer_id = peer_id;
    task.peer_name = peer_name;
    task.local_path = file;
    task.note = "send file";
    std::int64_t task_id = 0;
    {
        std::lock_guard lock(task_mutex_);
        auto added = task_store_.Add(task);
        if (added) {
            task_id = *added;
        }
    }
    status_ = "正在连接 " + peer_name + " ...";
    view_ = static_cast<int>(View::PeerActions);

    send_thread_ = std::jthread(
        [this, host, file, self, peer_name, task_id,
         interface_index](std::stop_token token) {
            const auto result = transfer::FileTransferClient::SendFile(
                host, transfer::kFileTransferPort, self, file,
                [this](const transfer::Progress& progress) {
                    if (progress.total != 0) {
                        screen_.Post([this, progress] {
                            status_ = std::format(
                                "发送中: {}/{} bytes",
                                progress.transferred, progress.total);
                            screen_.PostEvent(ftxui::Event::Custom);
                        });
                    }
                },
                token, interface_index);
            if (token.stop_requested()) {
                if (task_id != 0) {
                    std::lock_guard lock(task_mutex_);
                    (void)task_store_.UpdateStatus(
                        task_id, client::TransferTaskStatus::Failed,
                        "cancelled");
                }
                return;
            }
            screen_.Post([this, result, peer_name, task_id] {
                if (task_id != 0) {
                    std::lock_guard lock(task_mutex_);
                    (void)task_store_.UpdateStatus(
                        task_id,
                        result ? client::TransferTaskStatus::Success
                               : client::TransferTaskStatus::Failed,
                        result ? std::string{} : result.error());
                }
                status_ = result ? "文件已发送到 " + peer_name
                                 : "发送失败: " + result.error();
                screen_.PostEvent(ftxui::Event::Custom);
            });
        });
}

std::filesystem::path TuiApplication::ReceiveDirectory() const {
    auto directory = executable_directory_ / "received";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    return directory;
}

void TuiApplication::StartDirectorySend() {
    if (!transfer_peer_) {
        status_ = "请先选择一个用户";
        return;
    }
    std::error_code error;
    const std::filesystem::path directory = PathFromUtf8(file_path_);
    if (!std::filesystem::is_directory(directory, error)) {
        status_ = "目录不存在";
        return;
    }
    if (directory_send_thread_.joinable()) {
        directory_send_thread_.request_stop();
        directory_send_thread_.join();
    }

    transfer::Identity self;
    self.node_id = settings_.display_name + "|" + ipv4_.address;
    self.name = settings_.display_name;
    self.ip = ipv4_.address;
#if defined(_WIN32)
    self.platform = "Windows";
#else
    self.platform = "Linux";
#endif

    const auto host = transfer_peer_->ip;
    const auto peer_name = transfer_peer_->name;
    const auto interface_index = transfer_peer_->interface_index;
    const auto peer_id = transfer_peer_->id;
    client::TransferTask task;
    task.type = client::TransferTaskType::DirectorySend;
    task.status = client::TransferTaskStatus::Pending;
    task.initiator = client::TransferTaskInitiator::Local;
    task.peer_id = peer_id;
    task.peer_name = peer_name;
    task.local_path = directory;
    task.note = "send directory";
    std::int64_t task_id = 0;
    {
        std::lock_guard lock(task_mutex_);
        auto added = task_store_.Add(task);
        if (added) {
            task_id = *added;
        }
    }
    status_ = "正在连接 " + peer_name + " ...";
    view_ = static_cast<int>(View::PeerActions);

    directory_send_thread_ = std::jthread(
        [this, host, directory, self, peer_name, task_id,
         interface_index](std::stop_token token) {
            const auto result =
                transfer::DirectoryTransferClient::SendDirectory(
                    host, transfer::kDirectoryTransferPort, self, directory,
                    [this](const transfer::DirectoryProgress& progress) {
                        screen_.Post([this, progress] {
                            status_ = std::format(
                                "发送目录: {}/{} files, {}/{} bytes",
                                progress.files_done, progress.files_total,
                                progress.bytes_done, progress.bytes_total);
                            screen_.PostEvent(ftxui::Event::Custom);
                        });
                    },
                    token, interface_index);
            if (token.stop_requested()) {
                if (task_id != 0) {
                    std::lock_guard lock(task_mutex_);
                    (void)task_store_.UpdateStatus(
                        task_id, client::TransferTaskStatus::Failed,
                        "cancelled");
                }
                return;
            }
            screen_.Post([this, result, peer_name, task_id] {
                if (task_id != 0) {
                    std::lock_guard lock(task_mutex_);
                    (void)task_store_.UpdateStatus(
                        task_id,
                        result ? client::TransferTaskStatus::Success
                               : client::TransferTaskStatus::Failed,
                        result ? std::string{} : result.error());
                }
                status_ = result ? "目录已发送到 " + peer_name
                                 : "目录发送失败: " + result.error();
                screen_.PostEvent(ftxui::Event::Custom);
            });
        });
}

void TuiApplication::StartTransferServer() {
    transfer::Identity self;
    self.node_id = settings_.display_name + "|" + ipv4_.address;
    self.name = settings_.display_name;
    self.ip = ipv4_.address;
#if defined(_WIN32)
    self.platform = "Windows";
#else
    self.platform = "Linux";
#endif

    auto started = transfer_server_.Start(
        transfer::kFileTransferPort, self,
        [this](const transfer::IncomingFile& incoming) {
            auto decision =
                std::make_shared<std::promise<transfer::ReceiveDecision>>();
            auto future = decision->get_future();
            screen_.Post([this, incoming, decision] {
                incoming_file_ = incoming;
                incoming_decision_ = decision;
                incoming_destination_ = ReceiveDirectory();
                view_ = static_cast<int>(View::IncomingFile);
                status_ = "收到文件请求";
                screen_.PostEvent(ftxui::Event::Custom);
            });
            while (!transfer_server_.IsStopping()) {
                if (future.wait_for(std::chrono::milliseconds(100)) ==
                    std::future_status::ready) {
                    return future.get();
                }
            }
            transfer::ReceiveDecision rejected;
            rejected.reason = "接收服务已停止";
            return rejected;        },
        [this](const transfer::IncomingFile& incoming,
               const std::filesystem::path& path, std::string hash,
               std::string error) {
            {
                std::lock_guard lock(task_mutex_);
                const auto found = receive_task_ids_.find(incoming.name);
                if (found != receive_task_ids_.end()) {
                    (void)task_store_.UpdateStatus(
                        found->second,
                        error.empty() ? client::TransferTaskStatus::Success
                                      : client::TransferTaskStatus::Failed,
                        error.empty() ? hash : error);
                    receive_task_ids_.erase(found);
                }
            }
            screen_.Post([this, incoming, path, hash = std::move(hash),
                          error = std::move(error)] {
                if (!error.empty()) {
                    status_ = "接收完成但写入信息失败: " + error;
                } else {
                    status_ = "文件接收成功: " + PathToUtf8(path.filename()) +
                              "  来自 " + incoming.sender.name +
                              "  hash=" + hash.substr(0, 16) + "...";
                }
                screen_.PostEvent(ftxui::Event::Custom);
            });
        });
    if (!started) {
        status_ = "文件接收服务启动失败: " + started.error();
        backage::log(LogLevel::error,
                     "operation=file.listen result=failed error=" +
                         started.error());
    } else {
        backage::log(
            LogLevel::info,
            std::format("operation=file.listen port={}",
                        transfer::kFileTransferPort));
    }

    auto directory_started = directory_server_.Start(
        transfer::kDirectoryTransferPort, self,
        [this](const transfer::IncomingDirectory& incoming) {
            auto decision = std::make_shared<
                std::promise<transfer::DirectoryReceiveDecision>>();
            auto future = decision->get_future();
            screen_.Post([this, incoming, decision] {
                incoming_directory_ = incoming;
                incoming_directory_decision_ = decision;
                incoming_directory_destination_ = ReceiveDirectory();
                view_ = static_cast<int>(View::IncomingDirectory);
                status_ = "收到目录请求";
                screen_.PostEvent(ftxui::Event::Custom);
            });
            while (!directory_server_.IsStopping()) {
                if (future.wait_for(std::chrono::milliseconds(100)) ==
                    std::future_status::ready) {
                    return future.get();
                }
            }
            transfer::DirectoryReceiveDecision rejected;
            rejected.reason = "接收服务已停止";
            return rejected;
        },
        [this](const transfer::IncomingDirectory& incoming,
               const std::filesystem::path& path, std::string error) {
            {
                std::lock_guard lock(task_mutex_);
                const auto found = receive_task_ids_.find(incoming.name);
                if (found != receive_task_ids_.end()) {
                    (void)task_store_.UpdateStatus(
                        found->second,
                        error.empty() ? client::TransferTaskStatus::Success
                                      : client::TransferTaskStatus::Failed,
                        error.empty() ? std::string{"directory complete"}
                                      : error);
                    receive_task_ids_.erase(found);
                }
            }
            screen_.Post([this, incoming, path, error = std::move(error)] {
                if (!error.empty()) {
                    status_ = "目录接收失败: " + error;
                } else {
                    status_ = "目录接收成功: " + PathToUtf8(path.filename()) +
                              "  来自 " + incoming.sender.name;
                }
                screen_.PostEvent(ftxui::Event::Custom);
            });
        });
    if (!directory_started) {
        backage::log(
            LogLevel::error,
            "operation=directory.listen result=failed error=" +
                directory_started.error());
    } else {
        backage::log(
            LogLevel::info,
            std::format("operation=directory.listen port={}",
                        transfer::kDirectoryTransferPort));
    }
}

void TuiApplication::StopTransferServer() {
    transfer_server_.Stop();
    directory_server_.Stop();
}

void TuiApplication::ResolveIncomingFile(bool accepted) {
    if (!incoming_decision_) {
        return;
    }
    transfer::ReceiveDecision decision;
    decision.accepted = accepted;
    decision.destination = incoming_destination_;
    if (accepted) {
        std::error_code error;
        std::filesystem::create_directories(decision.destination, error);
        status_ = "正在接收文件到 " + PathToUtf8(decision.destination);
        if (incoming_file_) {
            selected_peer_ = discovery::DiscoveryPeer{
                .id = incoming_file_->sender.node_id,
                .name = incoming_file_->sender.name,
                .ip = incoming_file_->sender.ip,
            };
            client::TransferTask task;
            task.type = client::TransferTaskType::FileReceive;
            task.status = client::TransferTaskStatus::Pending;
            task.initiator = client::TransferTaskInitiator::Remote;
            task.peer_id = incoming_file_->sender.node_id;
            task.peer_name = incoming_file_->sender.name;
            task.local_path = decision.destination / incoming_file_->name;
            task.note = "receive file";
            std::lock_guard lock(task_mutex_);
            auto added = task_store_.Add(task);
            if (added) {
                receive_task_ids_[incoming_file_->name] = *added;
            }
        }
        view_ = static_cast<int>(View::PeerActions);
    } else {
        decision.reason = "用户拒绝接收";
        status_ = "已拒绝文件";
        view_ = static_cast<int>(View::LocalUsers);
    }
    incoming_decision_->set_value(std::move(decision));
    incoming_decision_.reset();
    incoming_file_.reset();
}

void TuiApplication::ResolveIncomingDirectory(bool accepted) {
    if (!incoming_directory_decision_) {
        return;
    }
    transfer::DirectoryReceiveDecision decision;
    decision.accepted = accepted;
    decision.destination = incoming_directory_destination_;
    if (accepted) {
        std::error_code error;
        std::filesystem::create_directories(decision.destination, error);
        status_ = "正在接收目录到 " + PathToUtf8(decision.destination);
        if (incoming_directory_) {
            selected_peer_ = discovery::DiscoveryPeer{
                .id = incoming_directory_->sender.node_id,
                .name = incoming_directory_->sender.name,
                .ip = incoming_directory_->sender.ip,
            };
            client::TransferTask task;
            task.type = client::TransferTaskType::DirectoryReceive;
            task.status = client::TransferTaskStatus::Pending;
            task.initiator = client::TransferTaskInitiator::Remote;
            task.peer_id = incoming_directory_->sender.node_id;
            task.peer_name = incoming_directory_->sender.name;
            task.local_path = decision.destination / incoming_directory_->name;
            task.note = "receive directory";
            std::lock_guard lock(task_mutex_);
            auto added = task_store_.Add(task);
            if (added) {
                receive_task_ids_[incoming_directory_->name] = *added;
            }
        }
        view_ = static_cast<int>(View::PeerActions);
    } else {
        decision.reason = "用户拒绝接收";
        status_ = "已拒绝目录";
        view_ = static_cast<int>(View::LocalUsers);
    }
    incoming_directory_decision_->set_value(std::move(decision));
    incoming_directory_decision_.reset();
    incoming_directory_.reset();
}

std::string TuiApplication::ManualGroupText(
    client::PeerMode mode, client::PeerFamily family) const {
    std::string text;
    for (const auto& peer : manual_peers_) {
        if (peer.mode != mode || peer.family != family) {
            continue;
        }
        if (!text.empty()) {
            text += '\n';
        }
        text += peer.address;
        if (mode == client::PeerMode::RealName) {
            text += " (" + peer.name + ")";
        }
    }
    return text.empty() ? "-" : text;
}

client::Language TuiApplication::SelectedLanguage() const noexcept {
    return language_index_ == 0 ? client::Language::SimplifiedChinese
                                : client::Language::English;
}

client::NetworkMode TuiApplication::SelectedNetworkMode() const noexcept {
    return network_mode_index_ == 0 ? client::NetworkMode::Ipv6
                                    : client::NetworkMode::Ipv4;
}

}  // namespace backage::tui
