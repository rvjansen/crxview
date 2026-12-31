import Foundation

func checkLibrary() async throws {
    let manager = FileManager.default
    let folder = manager.temporaryDirectory.appending(path: UUID().uuidString)
    try manager.createDirectory(at: folder, withIntermediateDirectories: false)
    defer { try? manager.removeItem(at: folder) }
    let source = Check.buildDirectory.appending(path: "books/Sample.inf")
    let target = folder.appending(path: "TEST.INF")
    try manager.copyItem(at: source, to: target)
    try Data().write(to: folder.appending(path: "ignore.txt"))
    let storage = folder.appending(path: "cache")
    let index = LibraryIndex(directory: storage)
    let initial = try await index.scan(folder)
    precondition(initial.count == 1)
    let book = await index.titled(initial[0])
    precondition(book.matches("test.inf") && book.matches("INFVIEWER") && !book.matches("missing"))

    await index.save()
    let reopened = LibraryIndex(directory: storage)
    let restored = try await reopened.scan(folder)
    let warm = await reopened.cached(restored)
    precondition(warm.pending.isEmpty && warm.rows == [book])
    _ = try await reopened.scan(storage)
    let revisited = try await reopened.scan(folder)
    let switched = await reopened.cached(revisited)
    precondition(switched.pending.isEmpty && switched.rows == [book])

    // Replace the file atomically with a different title of the same length.
    var data = try Data(contentsOf: source)
    let range = data.range(of: Data("infviewer".utf8))!
    data.replaceSubrange(range, with: "New Title".utf8)
    try data.write(to: target, options: .atomic)
    try manager.setAttributes([.modificationDate: book.modified], ofItemAtPath: target.path)
    let changed = try await index.scan(folder)
    let invalidated = await index.cached(changed)
    precondition(invalidated.pending == [0])
    let updated = await index.titled(changed[0])
    precondition(updated.revision.inode != book.revision.inode && updated.title == "New Title")
    await index.save()
    await index.forget(folder)
    let forgotten = try await index.scan(folder)
    let uncached = await index.cached(forgotten)
    precondition(uncached.pending == [0])
    try manager.removeItem(at: target)
    let empty = try await index.scan(folder)
    precondition(empty.isEmpty)

    // The local BookManager samples are optional on CI.
    let sample = Check.buildDirectory.appending(path: "../../boo/ELBECX01.BOO").standardizedFileURL
    if manager.fileExists(atPath: sample.path) {
        try manager.copyItem(at: sample, to: folder.appending(path: "sample.BOO"))
        let books = try await index.scan(folder)
        let entry = await index.titled(books[0])
        precondition(entry.matches("Supporting CICS/IMS Subsystem Guide"))
    }
    print("Checked library titles, search, replacement and removal")
}
