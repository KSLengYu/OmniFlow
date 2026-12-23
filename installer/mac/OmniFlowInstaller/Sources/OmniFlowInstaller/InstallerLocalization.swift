// Copyright (c) 2026 KSLengYu
// SPDX-License-Identifier: GPL-3.0-only

import Foundation
import Combine

enum InstallerLang: String {
    case zh
    case en
}

@MainActor
final class InstallerL10n: ObservableObject {
    static let shared = InstallerL10n()

    @Published var lang: InstallerLang

    private init() {
        let preferred = Locale.preferredLanguages.first?.lowercased() ?? ""
        lang = preferred.hasPrefix("zh") ? .zh : .en
    }

    func toggle() {
        lang = (lang == .zh) ? .en : .zh
    }

    func t(_ key: String) -> String {
        (lang == .zh ? Self.zh : Self.en)[key] ?? key
    }

    private static let zh: [String: String] = [
        "win_title": "OmniFlow 安装器",
        "badge_ver": "v1.0.0",
        "hero_title": "OmniFlow",
        "hero_sub": "macOS 与 Windows 跨系统键鼠共享、边缘传送带、剪贴板同步与 USB-C 直连",
        "lbl_detected_host": "本机",
        "lbl_path": "安装路径",
        "lbl_arch": "芯片架构",
        "status_installed": "已安装",
        "arch_choice_lbl": "目标架构",
        "arch_auto": "自动匹配",
        "arch_arm64": "Apple Silicon (arm64)",
        "arch_x86_64": "Intel (x86_64)",
        "dir_lbl": "安装位置",
        "dir_apps": "应用程序 (/Applications)",
        "dir_user_apps": "用户目录 (~/Applications)",
        "chk_launch": "安装后立即打开 OmniFlow",
        "chk_clear_quarantine": "清理隔离属性 (xattr)",
        "btn_install": "安装",
        "btn_reinstall": "重新安装",
        "btn_uninstall": "卸载",
        "btn_finish": "完成",
        "btn_close": "关闭",
        "btn_reveal": "在访达中显示",
        "author_repo": "GitHub 仓库",
        "prog_installing": "正在安装 OmniFlow...",
        "prog_uninstalling": "正在卸载 OmniFlow...",
        "done_install_title": "安装完成",
        "done_install_sub": "首次启动时请在系统设置中授予辅助功能权限，以启用跨屏键鼠。",
        "done_uninstall_title": "已卸载 OmniFlow",
        "done_uninstall_sub": "已结束运行进程并移除应用包。",
        "step_stop": "正在退出运行中的 OmniFlow...",
        "step_locate": "正在选择架构安装包: ",
        "step_copy": "正在写入目标目录: ",
        "step_xattr": "正在清理下载隔离属性...",
        "step_sign": "正在签名应用包...",
        "step_remove": "正在移除应用文件...",
        "step_done": "操作完成。",
        "err_missing_payload": "缺少对应架构安装包: "
    ]

    private static let en: [String: String] = [
        "win_title": "OmniFlow Installer",
        "badge_ver": "v1.0.0",
        "hero_title": "OmniFlow",
        "hero_sub": "Cross-OS keyboard and mouse sharing, edge file transfer, clipboard sync, and USB-C bridge",
        "lbl_detected_host": "This Mac",
        "lbl_path": "Location",
        "lbl_arch": "Architecture",
        "status_installed": "Installed",
        "arch_choice_lbl": "Target Build",
        "arch_auto": "Auto",
        "arch_arm64": "Apple Silicon (arm64)",
        "arch_x86_64": "Intel (x86_64)",
        "dir_lbl": "Install Location",
        "dir_apps": "Applications (/Applications)",
        "dir_user_apps": "User Applications (~/Applications)",
        "chk_launch": "Launch OmniFlow after installing",
        "chk_clear_quarantine": "Clear Gatekeeper quarantine (xattr)",
        "btn_install": "Install",
        "btn_reinstall": "Reinstall",
        "btn_uninstall": "Uninstall",
        "btn_finish": "Finish",
        "btn_close": "Close",
        "btn_reveal": "Reveal in Finder",
        "author_repo": "GitHub Repository",
        "prog_installing": "Installing OmniFlow...",
        "prog_uninstalling": "Uninstalling OmniFlow...",
        "done_install_title": "Installation Complete",
        "done_install_sub": "Grant Accessibility permission in System Settings on first launch to enable input sharing.",
        "done_uninstall_title": "OmniFlow Uninstalled",
        "done_uninstall_sub": "Stopped running instances and removed the application bundle.",
        "step_stop": "Stopping running OmniFlow instance...",
        "step_locate": "Selecting architecture payload: ",
        "step_copy": "Installing bundle to: ",
        "step_xattr": "Clearing quarantine metadata...",
        "step_sign": "Signing application bundle...",
        "step_remove": "Removing installed bundle...",
        "step_done": "All steps completed.",
        "err_missing_payload": "Missing bundled payload for architecture: "
    ]
}
