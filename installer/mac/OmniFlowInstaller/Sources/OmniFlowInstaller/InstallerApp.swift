// Copyright (c) 2026 KSLengYu
// SPDX-License-Identifier: GPL-3.0-only

import AppKit
import SwiftUI

@main
@MainActor
final class OmniFlowInstallerDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private var window: NSWindow?

    static func main() {
        let app = NSApplication.shared
        let delegate = OmniFlowInstallerDelegate()
        app.delegate = delegate
        app.setActivationPolicy(.regular)
        app.run()
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        if let appIcon = Bundle.main.image(forResource: "AppIcon") {
            NSApp.applicationIconImage = appIcon
        }

        let content = InstallerRootView(onClose: { [weak self] in
            self?.window?.close()
            NSApp.terminate(nil)
        })

        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 580, height: 458),
            styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView],
            backing: .buffered,
            defer: false
        )
        win.title = InstallerL10n.shared.t("win_title")
        win.titleVisibility = .hidden
        win.titlebarAppearsTransparent = true
        win.isMovableByWindowBackground = true
        win.backgroundColor = .windowBackgroundColor
        win.contentViewController = NSHostingController(rootView: content)
        win.delegate = self
        win.center()
        win.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        window = win
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        true
    }
}

private struct InstallerRootView: View {
    @StateObject private var vm = InstallerViewModel()
    @ObservedObject private var l10n = InstallerL10n.shared
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var hoveringAuthor = false
    let onClose: () -> Void

    var body: some View {
        VStack(spacing: 0) {
            titlebarStrip
                .frame(height: 36)

            heroHeader
                .padding(.horizontal, 24)
                .padding(.top, 2)
                .padding(.bottom, 18)

            Group {
                switch vm.phase {
                case .setup:
                    setupView
                case .working:
                    workingView
                case .done:
                    doneView
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
            .padding(.horizontal, 24)
            .animation(reduceMotion ? nil : .easeInOut(duration: 0.18), value: vm.phase)

            footerBar
        }
        .frame(width: 580, height: 458)
        .background(Color(nsColor: .windowBackgroundColor))
    }

    private var titlebarStrip: some View {
        HStack {
            Spacer()
            Picker("", selection: $l10n.lang) {
                Text("中文").tag(InstallerLang.zh)
                Text("EN").tag(InstallerLang.en)
            }
            .labelsHidden()
            .pickerStyle(.segmented)
            .controlSize(.small)
            .frame(width: 96)
            .padding(.trailing, 18)
            .accessibilityLabel("Language")
        }
    }

    private var heroHeader: some View {
        HStack(alignment: .center, spacing: 14) {
            if let icon = appHeroIcon() {
                Image(nsImage: icon)
                    .resizable()
                    .interpolation(.high)
                    .aspectRatio(contentMode: .fit)
                    .frame(width: 54, height: 54)
                    .shadow(color: Color.black.opacity(0.18), radius: 6, x: 0, y: 2)
                    .accessibilityHidden(true)
            }

            VStack(alignment: .leading, spacing: 3) {
                HStack(alignment: .firstTextBaseline, spacing: 8) {
                    Text(l10n.t("hero_title"))
                        .font(.system(size: 20, weight: .bold))
                        .foregroundStyle(.primary)

                    Text(l10n.t("badge_ver"))
                        .font(.system(size: 11, weight: .medium))
                        .foregroundStyle(.secondary)
                        .padding(.horizontal, 7)
                        .padding(.vertical, 2)
                        .background(Color.primary.opacity(0.06))
                        .overlay(
                            Capsule()
                                .strokeBorder(Color(nsColor: .separatorColor).opacity(0.65), lineWidth: 0.5)
                        )
                        .clipShape(Capsule())
                }

                Text(l10n.t("hero_sub"))
                    .font(.system(size: 12.5))
                    .foregroundStyle(.secondary)
                    .lineLimit(2)
                    .fixedSize(horizontal: false, vertical: true)
            }

            Spacer(minLength: 8)

            if vm.phase == .setup {
                HStack(spacing: 5) {
                    Image(systemName: "cpu")
                        .font(.system(size: 11, weight: .medium))
                        .accessibilityHidden(true)
                    Text(vm.detectedArch == .arm64 ? "Apple Silicon" : "Intel")
                        .font(.system(size: 11.5, weight: .medium))
                }
                .foregroundStyle(.secondary)
                .padding(.horizontal, 9)
                .padding(.vertical, 4)
                .background(Color.primary.opacity(0.05))
                .overlay(
                    Capsule()
                        .strokeBorder(Color(nsColor: .separatorColor).opacity(0.6), lineWidth: 0.5)
                )
                .clipShape(Capsule())
                .fixedSize()
            }
        }
    }

    private var setupView: some View {
        VStack(alignment: .leading, spacing: 12) {
            VStack(spacing: 0) {
                HStack(alignment: .center, spacing: 12) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(l10n.t("arch_choice_lbl"))
                            .font(.system(size: 13, weight: .medium))
                            .foregroundStyle(.primary)
                        Text("\(l10n.t("lbl_detected_host")): \(vm.detectedArch.label)")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    Picker("", selection: $vm.archChoice) {
                        Text("\(l10n.t("arch_auto")) (\(vm.detectedArch.rawValue))").tag(ArchChoice.auto)
                        Text(l10n.t("arch_arm64")).tag(ArchChoice.arm64)
                        Text(l10n.t("arch_x86_64")).tag(ArchChoice.x86_64)
                    }
                    .labelsHidden()
                    .pickerStyle(.menu)
                    .frame(width: 210)
                    .accessibilityLabel(l10n.t("arch_choice_lbl"))
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 12)

                Divider()
                    .padding(.leading, 14)

                HStack(alignment: .center, spacing: 12) {
                    VStack(alignment: .leading, spacing: 2) {
                        HStack(spacing: 6) {
                            Text(l10n.t("dir_lbl"))
                                .font(.system(size: 13, weight: .medium))
                                .foregroundStyle(.primary)
                            if vm.existingInstalled {
                                Text(l10n.t("status_installed"))
                                    .font(.system(size: 10, weight: .semibold))
                                    .foregroundStyle(Color(nsColor: .systemGreen))
                                    .padding(.horizontal, 6)
                                    .padding(.vertical, 1.5)
                                    .background(Color(nsColor: .systemGreen).opacity(0.14))
                                    .clipShape(Capsule())
                            }
                        }
                        Text(vm.destination.appPath)
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                            .truncationMode(.middle)
                    }
                    Spacer()
                    Picker("", selection: $vm.destination) {
                        Text(l10n.t("dir_apps")).tag(InstallDestination.systemApplications)
                        Text(l10n.t("dir_user_apps")).tag(InstallDestination.userApplications)
                    }
                    .labelsHidden()
                    .pickerStyle(.menu)
                    .frame(width: 210)
                    .accessibilityLabel(l10n.t("dir_lbl"))
                    .onChange(of: vm.destination) { _, _ in
                        vm.refreshInstalledState()
                    }
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 12)

                Divider()
                    .padding(.leading, 14)

                HStack {
                    Text(l10n.t("chk_clear_quarantine"))
                        .font(.system(size: 13))
                        .foregroundStyle(.primary)
                    Spacer()
                    Toggle("", isOn: $vm.clearQuarantine)
                        .labelsHidden()
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .accessibilityLabel(l10n.t("chk_clear_quarantine"))
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 11)

                Divider()
                    .padding(.leading, 14)

                HStack {
                    Text(l10n.t("chk_launch"))
                        .font(.system(size: 13))
                        .foregroundStyle(.primary)
                    Spacer()
                    Toggle("", isOn: $vm.launchAfter)
                        .labelsHidden()
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .accessibilityLabel(l10n.t("chk_launch"))
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 11)
            }
            .background(Color(nsColor: .controlBackgroundColor))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(Color(nsColor: .separatorColor).opacity(0.7), lineWidth: 0.5)
            )
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))

            if let err = vm.errorMessage {
                HStack(alignment: .top, spacing: 8) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 12))
                        .foregroundStyle(.red)
                        .padding(.top, 1)
                        .accessibilityHidden(true)
                    Text(err)
                        .font(.system(size: 11.5))
                        .foregroundStyle(.primary)
                        .textSelection(.enabled)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                .padding(.horizontal, 12)
                .padding(.vertical, 8)
                .background(Color.red.opacity(0.09))
                .overlay(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .strokeBorder(Color.red.opacity(0.3), lineWidth: 0.5)
                )
                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            }
        }
    }

    private var workingView: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline) {
                Text(vm.lastActionWasUninstall ? l10n.t("prog_uninstalling") : l10n.t("prog_installing"))
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(.primary)
                Spacer()
                Text("\(Int(vm.progress))%")
                    .font(.system(size: 13, weight: .medium).monospacedDigit())
                    .foregroundStyle(.secondary)
            }

            ProgressView(value: vm.progress, total: 100)
                .progressViewStyle(.linear)

            ScrollViewReader { proxy in
                ScrollView {
                    LazyVStack(alignment: .leading, spacing: 4) {
                        ForEach(Array(vm.logs.enumerated()), id: \.offset) { idx, line in
                            Text(line)
                                .font(.system(size: 11, design: .monospaced))
                                .foregroundStyle(.secondary)
                                .frame(maxWidth: .infinity, alignment: .leading)
                                .id(idx)
                        }
                    }
                    .padding(10)
                }
                .onChange(of: vm.logs.count) { _, newCount in
                    if newCount > 0 {
                        if reduceMotion {
                            proxy.scrollTo(newCount - 1, anchor: .bottom)
                        } else {
                            withAnimation(.easeOut(duration: 0.15)) {
                                proxy.scrollTo(newCount - 1, anchor: .bottom)
                            }
                        }
                    }
                }
            }
            .frame(maxWidth: .infinity, minHeight: 150, maxHeight: .infinity)
            .background(Color(nsColor: .textBackgroundColor))
            .overlay(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .strokeBorder(Color(nsColor: .separatorColor).opacity(0.65), lineWidth: 0.5)
            )
            .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
        }
        .padding(16)
        .background(Color(nsColor: .controlBackgroundColor))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(Color(nsColor: .separatorColor).opacity(0.7), lineWidth: 0.5)
        )
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .padding(.bottom, 16)
    }

    private var doneView: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .center, spacing: 12) {
                Image(systemName: "checkmark.circle.fill")
                    .font(.system(size: 28))
                    .foregroundStyle(Color(nsColor: .systemGreen))
                    .accessibilityHidden(true)

                VStack(alignment: .leading, spacing: 3) {
                    Text(vm.lastActionWasUninstall ? l10n.t("done_uninstall_title") : l10n.t("done_install_title"))
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(.primary)
                    Text(vm.lastActionWasUninstall ? l10n.t("done_uninstall_sub") : l10n.t("done_install_sub"))
                        .font(.system(size: 12.5))
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            .padding(16)

            if !vm.lastActionWasUninstall {
                Divider()
                    .padding(.leading, 16)

                HStack(alignment: .center, spacing: 12) {
                    Text(l10n.t("lbl_path"))
                        .font(.system(size: 12.5))
                        .foregroundStyle(.secondary)
                        .frame(width: 82, alignment: .leading)
                    Text(vm.destination.appPath)
                        .font(.system(size: 12.5, weight: .medium))
                        .foregroundStyle(.primary)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .textSelection(.enabled)
                    Spacer()
                    Button {
                        vm.revealInstalledApp()
                    } label: {
                        Label(l10n.t("btn_reveal"), systemImage: "folder")
                            .font(.system(size: 11.5, weight: .medium))
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 12)

                Divider()
                    .padding(.leading, 16)

                HStack(alignment: .center, spacing: 12) {
                    Text(l10n.t("lbl_arch"))
                        .font(.system(size: 12.5))
                        .foregroundStyle(.secondary)
                        .frame(width: 82, alignment: .leading)
                    Text(vm.resolvedArch.label)
                        .font(.system(size: 12.5, weight: .medium))
                        .foregroundStyle(.primary)
                    Spacer()
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 12)
            }
        }
        .background(Color(nsColor: .controlBackgroundColor))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(Color(nsColor: .separatorColor).opacity(0.7), lineWidth: 0.5)
        )
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
    }

    private var footerBar: some View {
        VStack(spacing: 0) {
            Divider()
            HStack(alignment: .center, spacing: 10) {
                Button(action: { vm.openGitHub() }) {
                    HStack(spacing: 9) {
                        Group {
                            if let avatar = vm.authorAvatar {
                                Image(nsImage: avatar)
                                    .resizable()
                                    .interpolation(.high)
                                    .scaledToFill()
                            } else {
                                Image(systemName: "person.crop.circle.fill")
                                    .resizable()
                                    .foregroundStyle(.secondary)
                            }
                        }
                        .frame(width: 30, height: 30)
                        .clipShape(Circle())
                        .overlay(
                            Circle()
                                .strokeBorder(Color.primary.opacity(hoveringAuthor ? 0.25 : 0.14), lineWidth: 0.75)
                        )

                        VStack(alignment: .leading, spacing: 1) {
                            HStack(spacing: 5) {
                                Text(vm.authorDisplayName)
                                    .font(.system(size: 12, weight: .semibold))
                                    .foregroundStyle(.primary)
                                Text("@KSLengYu")
                                    .font(.system(size: 11))
                                    .foregroundStyle(.secondary)
                            }
                            HStack(spacing: 3) {
                                Text(l10n.t("author_repo"))
                                    .font(.system(size: 10.5))
                                    .foregroundStyle(.secondary)
                                Image(systemName: "arrow.up.right")
                                    .font(.system(size: 8.5, weight: .semibold))
                                    .foregroundStyle(.tertiary)
                                    .accessibilityHidden(true)
                            }
                        }
                    }
                    .padding(.horizontal, 8)
                    .padding(.vertical, 5)
                    .background(Color.primary.opacity(hoveringAuthor ? 0.06 : 0))
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    .contentShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                }
                .buttonStyle(.plain)
                .onHover { inside in
                    hoveringAuthor = inside
                }
                .help("https://github.com/KSLengYu/OmniFlow")
                .accessibilityLabel("\(vm.authorDisplayName) @KSLengYu \(l10n.t("author_repo"))")

                Spacer()

                if vm.phase == .setup {
                    if vm.existingInstalled {
                        Button(l10n.t("btn_uninstall")) { vm.startUninstall() }
                            .buttonStyle(.bordered)
                            .controlSize(.large)
                            .tint(.red)
                    }
                    Button(l10n.t("btn_close")) { onClose() }
                        .buttonStyle(.bordered)
                        .controlSize(.large)
                        .keyboardShortcut(.cancelAction)
                    Button(vm.existingInstalled ? l10n.t("btn_reinstall") : l10n.t("btn_install")) {
                        vm.startInstall()
                    }
                    .buttonStyle(.borderedProminent)
                    .controlSize(.large)
                    .keyboardShortcut(.defaultAction)
                } else if vm.phase == .working {
                    HStack(spacing: 7) {
                        ProgressView()
                            .controlSize(.small)
                        Text(vm.lastActionWasUninstall ? l10n.t("prog_uninstalling") : l10n.t("prog_installing"))
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    }
                } else if vm.phase == .done {
                    Button(l10n.t("btn_finish")) { onClose() }
                        .buttonStyle(.borderedProminent)
                        .controlSize(.large)
                        .keyboardShortcut(.defaultAction)
                }
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            .background(.bar)
        }
    }

    private func appHeroIcon() -> NSImage? {
        if let appIcon = Bundle.main.image(forResource: "AppIcon") {
            return appIcon
        }
        if let url = Bundle.main.url(forResource: "icon", withExtension: "png") {
            return NSImage(contentsOf: url)
        }
        return nil
    }
}
