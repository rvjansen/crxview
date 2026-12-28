import Foundation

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
    private var cache: [URL: LibraryEntry] = [:]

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
        let paths = Set(entries.map(\.id))
        cache = cache.filter { paths.contains($0.key) }
        return entries.sorted { $0.name < $1.name }
    }

    func titled(_ entry: LibraryEntry) -> LibraryEntry {
        if let saved = cache[entry.id], saved.revision == entry.revision,
           saved.remote == entry.remote { return saved }
        var result = entry
        if !entry.remote, ["boo", "inf", "hlp"].contains(entry.id.pathExtension.lowercased()),
           let handle = inf_open(entry.id.path, nil) {
            defer { inf_close(handle) }
            result.title = String(cString: inf_title(handle)).trimmingCharacters(in: .whitespacesAndNewlines)
        }
        cache[entry.id] = result
        return result
    }
}
