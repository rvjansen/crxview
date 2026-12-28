import Foundation
import CryptoKit

struct LibraryEntry: Identifiable, Equatable {
    let id: URL
    let revision: MarkdownRevision
    let remote: Bool
    var title = ""
    var name: String { id.lastPathComponent }
    var modified: Date {
        Date(timeIntervalSince1970: Double(revision.seconds) + Double(revision.nanoseconds) / 1e9)
    }

    func matches(_ query: String) -> Bool {
        query.isEmpty || name.localizedCaseInsensitiveContains(query)
            || title.localizedCaseInsensitiveContains(query)
    }
}

// Serialize title reads and keep only strings, never open books, between scans.
actor LibraryIndex {
    private struct SavedTitle: Codable {
        let revision: MarkdownRevision
        let title: String
    }

    private let directory: URL
    private var activeFolder: URL?
    private var listedParent: String?
    private var cache: [String: SavedTitle] = [:]
    private var changes = 0

    init(directory: URL = URL.cachesDirectory.appending(path: "crxview/LibraryTitles")) {
        self.directory = directory
    }

    private func cacheFile(_ folder: URL) -> URL {
        let key = SHA256.hash(data: Data(folder.path.utf8)).map { String(format: "%02x", $0) }.joined()
        return directory.appending(path: key + ".json")
    }

    func save() {
        guard changes > 0, let folder = activeFolder else { return }
        do {
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            try JSONEncoder().encode(cache).write(to: cacheFile(folder), options: .atomic)
            changes = 0
        } catch {
            // A read-only or full cache directory must not prevent browsing.
        }
    }

    func forget(_ folder: URL) {
        if activeFolder == folder {
            activeFolder = nil
            listedParent = nil
            cache.removeAll()
            changes = 0
        }
        try? FileManager.default.removeItem(at: cacheFile(folder))
    }

    func scan(_ folder: URL) throws -> [LibraryEntry] {
        let keys: Set<URLResourceKey> = [.isRegularFileKey, .ubiquitousItemDownloadingStatusKey]
        let urls = try FileManager.default.contentsOfDirectory(at: folder,
            includingPropertiesForKeys: Array(keys), options: .skipsHiddenFiles)
        var entries = [LibraryEntry]()
        for url in urls {
            try Task.checkCancellation()
            guard ["boo", "inf", "hlp", "pdf", "djvu", "djv", "md", "markdown"]
                .contains(url.pathExtension.lowercased()),
                let info = try? url.resourceValues(forKeys: keys), info.isRegularFile == true,
                let revision = MarkdownRevision(url) else { continue }
            let remote = info.ubiquitousItemDownloadingStatus == .notDownloaded
            entries.append(LibraryEntry(id: url, revision: revision, remote: remote))
        }
        // Foundation may resolve a folder alias while enumerating its children.
        listedParent = entries.first?.id.deletingLastPathComponent().path
        if activeFolder != folder {
            save()
            activeFolder = folder
            changes = 0
            cache = (try? JSONDecoder().decode([String: SavedTitle].self,
                                               from: Data(contentsOf: cacheFile(folder)))) ?? [:]
        }
        let paths = Set(entries.map(\.id.path))
        let count = cache.count
        cache = cache.filter { paths.contains($0.key) }
        if cache.count != count {
            changes += 1
            save()
        }
        return entries.sorted { $0.name < $1.name }
    }

    // Return all known titles in one pass so search and sorting work immediately.
    func cached(_ files: [LibraryEntry]) -> (rows: [LibraryEntry], pending: [Int]) {
        var rows = files
        var pending = [Int]()
        for (i, file) in files.enumerated() {
            if let saved = cache[file.id.path], saved.revision == file.revision {
                rows[i].title = saved.title
            } else if !file.remote && ["boo", "inf", "hlp"].contains(file.id.pathExtension.lowercased()) {
                pending.append(i)
            }
        }
        return (rows, pending)
    }

    func titled(_ entry: LibraryEntry) -> LibraryEntry {
        guard !Task.isCancelled, entry.id.deletingLastPathComponent().path == listedParent else {
            return entry
        }
        var result = entry
        if !entry.remote, ["boo", "inf", "hlp"].contains(entry.id.pathExtension.lowercased()),
           let handle = inf_open(entry.id.path, nil) {
            defer { inf_close(handle) }
            result.title = String(cString: inf_title(handle)).trimmingCharacters(in: .whitespacesAndNewlines)
            cache[entry.id.path] = SavedTitle(revision: entry.revision, title: result.title)
            changes += 1
            // Checkpoint long first-time imports.
            if changes >= 50 { save() }
        }
        return result
    }
}
