import SwiftUI

struct BookLibrary: View {
    @Environment(\.openWindow) private var openWindow
    @Environment(\.scenePhase) private var phase
    @AppStorage("libraryFolder") private var folder = ""
    @State private var folders = UserDefaults.standard.stringArray(forKey: "libraryFolders") ?? []
    @State private var index = LibraryIndex()
    @State private var files = [LibraryEntry]()
    @State private var rows = [LibraryEntry]()
    @State private var selection: URL?
    @State private var order = [KeyPathComparator(\LibraryEntry.name, comparator: .localizedStandard)]
    @State private var query = ""
    @State private var refresh = UUID()
    @State private var error: String?
    @State private var loading = false

    private func choose() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.prompt = "Add Folder"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        if !folders.contains(url.path) {
            folders.append(url.path)
            UserDefaults.standard.set(folders, forKey: "libraryFolders")
        }
        folder = url.path
    }

    private func open(_ url: URL) {
        openWindow(value: url)
    }

    var body: some View {
        let visible = rows.filter { $0.matches(query) }.sorted(using: order)
        VStack(spacing: 0) {
            HStack {
                Picker("Folder", selection: $folder) {
                    if folders.isEmpty { Text("No folder selected").tag("") }
                    ForEach(folders, id: \.self) { path in
                        Text((path as NSString).abbreviatingWithTildeInPath).tag(path)
                    }
                }
                Button("Add Folder…", action: choose)
                Button {
                    let forgotten = URL(fileURLWithPath: folder, isDirectory: true)
                    Task { await index.forget(forgotten) }
                    folders.removeAll { $0 == folder }
                    UserDefaults.standard.set(folders, forKey: "libraryFolders")
                    folder = folders.first ?? ""
                } label: { Label("Forget Folder", systemImage: "minus.circle") }
                .labelStyle(.iconOnly).disabled(folder.isEmpty)
                .help("Forget this folder without deleting any files")
                Button { refresh = UUID() } label: {
                    Label("Refresh", systemImage: "arrow.clockwise")
                }.keyboardShortcut("r").disabled(folder.isEmpty)
            }.padding(12)
            Divider()
            Table(visible, selection: $selection, sortOrder: $order) {
                TableColumn("Filename", value: \.name) { row in
                    HStack(spacing: 4) {
                        if row.remote { Image(systemName: "icloud").help("Stored in iCloud") }
                        Text(row.name).lineLimit(1).truncationMode(.middle).help(row.name)
                    }
                }.width(min: 120, ideal: 128, max: 132)
                TableColumn("Title", value: \.title) { row in
                    Text(row.title).lineLimit(1).help(row.title)
                }.width(min: 200, ideal: 200, max: .infinity)
                TableColumn("Modified", value: \.modified) { row in
                    Text(row.modified.formatted(date: .numeric, time: .standard))
                        .lineLimit(1)
                        .frame(maxWidth: .infinity, alignment: .trailing)
                }.width(min: 155, ideal: 160, max: 165)
            }
            .contextMenu(forSelectionType: URL.self) { ids in
                if let url = ids.first {
                    Button("Open") { open(url) }
                    Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([url]) }
                }
            } primaryAction: { ids in
                if let url = ids.first { open(url) }
            }
            .overlay {
                if visible.isEmpty && !loading {
                    Text(error ?? (folder.isEmpty ? "Add a folder to browse your books."
                        : query.isEmpty ? "No supported books in this folder." : "No matching books."))
                        .foregroundStyle(.secondary).padding()
                }
            }
            Divider()
            HStack {
                Text("\(visible.count) of \(rows.count) books").foregroundStyle(.secondary)
                if loading { ProgressView().controlSize(.small) }
                Spacer()
                Button("Open") { if let selection { open(selection) } }
                    .disabled(!visible.contains { $0.id == selection })
                    .keyboardShortcut(.defaultAction)
            }.padding(10)
        }
        .frame(minWidth: 650, minHeight: 340)
        .searchable(text: $query, prompt: "Filename or title")
        .onValueChange(of: folder) { _ in
            query = ""
            selection = nil
            files = []
            refresh = UUID()
        }
        .onValueChange(of: phase) { if $0 == .active { refresh = UUID() } }
        .task(id: refresh) {
            guard !folder.isEmpty else { error = nil; return }
            let url = URL(fileURLWithPath: folder, isDirectory: true)
            while !Task.isCancelled {
                do {
                    let entries = try await index.scan(url)
                    try Task.checkCancellation()
                    error = nil
                    if entries != files { files = entries }
                } catch {
                    guard !Task.isCancelled else { return }
                    self.error = error.localizedDescription
                    files = []
                }
                try? await Task.sleep(for: .seconds(4))
            }
        }
        .task(id: files) {
            let snapshot = files
            let batch = await index.cached(snapshot)
            guard !Task.isCancelled else { return }
            rows = batch.rows
            loading = !batch.pending.isEmpty
            for i in batch.pending {
                let entry = await index.titled(snapshot[i])
                guard !Task.isCancelled else { break }
                if rows[i] != entry { rows[i] = entry }
            }
            await index.save()
            guard !Task.isCancelled else { return }
            loading = false
        }
    }
}
