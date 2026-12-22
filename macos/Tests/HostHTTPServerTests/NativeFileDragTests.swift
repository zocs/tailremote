import AppKit
import CoreGraphics
import Foundation
import XCTest
@testable import TailRemote

final class NativeFileDragTests: XCTestCase {
    func testRunEventSequenceAlwaysPostsMouseUpWhenSessionFailsToStart() async {
        let geom = NativeFileDrag.computeDragGeometry(
            normX: 0.5,
            normY: 0.5,
            displayBounds: CGRect(x: 0, y: 0, width: 1000, height: 800),
            primaryDisplayHeight: 800,
            steps: 3
        )
        var postedTypes: [CGEventType] = []

        let outcome = await NativeFileDrag.runEventSequence(
            geometry: geom,
            postMouseEvent: { type, _, _ in
                postedTypes.append(type)
                return true
            },
            waitForSessionStart: { false },
            waitForSessionEnd: { .copy },
            stepDelayMs: 0,
            settleBeforeDownMs: 0,
            hoverBeforeUpMs: 0
        )

        XCTAssertEqual(outcome, .rejected)
        XCTAssertEqual(postedTypes, [.mouseMoved, .leftMouseDown, .leftMouseUp])
    }

    @MainActor
    func testRunEventSequenceCancellationAfterMouseDownPostsMouseUpAndAborts() async {
        let geom = NativeFileDrag.computeDragGeometry(
            normX: 0.5,
            normY: 0.5,
            displayBounds: CGRect(x: 0, y: 0, width: 1000, height: 800),
            primaryDisplayHeight: 800,
            steps: 4
        )
        var postedEvents: [(CGEventType, CGPoint)] = []
        var timeline: [String] = []
        var startedDragCont: CheckedContinuation<Void, Never>?

        let task = Task { @MainActor in
            await NativeFileDrag.runEventSequence(
                geometry: geom,
                postMouseEvent: { type, point, _ in
                    postedEvents.append((type, point))
                    if type == .leftMouseDown { timeline.append("mouseDown") }
                    if type == .leftMouseUp { timeline.append("mouseUp") }
                    if type == .leftMouseDragged, let cont = startedDragCont {
                        startedDragCont = nil
                        cont.resume()
                    }
                    return true
                },
                postCancelKey: {
                    timeline.append("escape")
                },
                waitForSessionStart: { true },
                waitForSessionEnd: { .copy },
                stepDelayMs: 60,
                settleBeforeDownMs: 0,
                hoverBeforeUpMs: 60
            )
        }

        await withCheckedContinuation { cont in
            startedDragCont = cont
        }
        task.cancel()
        let outcome = await task.value

        XCTAssertEqual(outcome, .cancelled)
        XCTAssertTrue(postedEvents.contains { $0.0 == .leftMouseDown })
        let upEvents = postedEvents.filter { $0.0 == .leftMouseUp }
        XCTAssertEqual(upEvents.count, 1, "Must post exactly one leftMouseUp to avoid stuck mouse button")
        XCTAssertEqual(upEvents.first?.1, geom.startCG, "Cancelled drag should release at safe startCG, not targetCG")
        XCTAssertEqual(timeline, ["mouseDown", "escape", "mouseUp"], "Escape cancel key must be posted strictly before leftMouseUp")
    }

    @MainActor
    func testRunEventSequenceFailedMouseUpAtTargetRetriesReleaseAtStartCG() async {
        let geom = NativeFileDrag.computeDragGeometry(
            normX: 0.5,
            normY: 0.5,
            displayBounds: CGRect(x: 0, y: 0, width: 1000, height: 800),
            primaryDisplayHeight: 800,
            steps: 2
        )
        var mouseUpAttempts: [CGPoint] = []

        let outcome = await NativeFileDrag.runEventSequence(
            geometry: geom,
            postMouseEvent: { type, point, _ in
                if type == .leftMouseUp {
                    mouseUpAttempts.append(point)
                    return point == geom.startCG
                }
                return true
            },
            waitForSessionStart: { true },
            waitForSessionEnd: { .copy },
            stepDelayMs: 0,
            settleBeforeDownMs: 0,
            hoverBeforeUpMs: 0
        )

        XCTAssertEqual(outcome, .indeterminate)
        XCTAssertEqual(mouseUpAttempts, [geom.targetCG, geom.startCG])
    }

    @MainActor
    func testHostControllerPreservesGeneralPasteboardOnAcceptedNativeDragAndFallsBackOnRejection() async throws {
        let fm = FileManager.default
        let clipDir = fm.temporaryDirectory.appendingPathComponent("TailRemoteClipboard", isDirectory: true)
        try fm.createDirectory(at: clipDir, withIntermediateDirectories: true)
        let testFileName = "native-drag-unit-\(UUID().uuidString).txt"
        let testFileURL = clipDir.appendingPathComponent(testFileName)
        try Data("native-drag-payload".utf8).write(to: testFileURL)
        defer { try? fm.removeItem(at: testFileURL) }

        let pb = NSPasteboard.withUniqueName()
        defer { pb.releaseGlobally() }
        let sentinel = "TAILREMOTE_UNIT_SENTINEL_\(UUID().uuidString)"
        pb.clearContents()
        pb.setString(sentinel, forType: .string)

        // 1. Accepted native drag leaves pasteboard untouched and never calls pasteAtAction.
        let hostAccept = HostController()
        hostAccept.transfer.pasteboard = pb
        var draggedURLs: [URL] = []
        var acceptPasteCalled = false
        hostAccept.pasteAtAction = { _, _, _, _ in
            acceptPasteCalled = true
            return true
        }
        hostAccept.nativeFileDrag = NativeFileDrag(
            hasPostEventAccess: { true },
            displayBoundsProvider: { _ in CGRect(x: 0, y: 0, width: 1440, height: 900) },
            primaryDisplayHeightProvider: { 900 },
            executor: { urls, _, _ in
                draggedURLs = urls
                return .init(outcome: .dropped)
            }
        )

        let body = try JSONSerialization.data(withJSONObject: [
            "files": [testFileName],
            "paste": true,
            "x": 0.42,
            "y": 0.68,
        ])
        let req = HostRequest(
            method: "POST",
            path: "/api/clipboard",
            body: body,
            local: true,
            direct: false,
            directToken: nil,
            clientIP: nil,
            hostHeader: "127.0.0.1:17581",
            query: [:]
        )

        let acceptResp = await hostAccept.handle(req)
        XCTAssertEqual(acceptResp.status, 200)
        let acceptJSON = try JSONObject.decode(acceptResp.body)
        XCTAssertEqual(acceptJSON["pasted"] as? Bool, true)
        XCTAssertEqual(acceptJSON["dropped"] as? Bool, true)
        XCTAssertEqual(draggedURLs.map(\.lastPathComponent), [testFileName])
        XCTAssertFalse(acceptPasteCalled)
        XCTAssertEqual(pb.string(forType: .string), sentinel, "Pasteboard must remain untouched after accepted native drag")

        // 2. Rejected native drag falls back to writing file URLs to isolated pasteboard and invoking injected pasteAtAction.
        let hostReject = HostController()
        hostReject.transfer.pasteboard = pb
        var pasteArgs: (Double, Double, CGDirectDisplayID)?
        hostReject.pasteAtAction = { x, y, displayID, _ in
            pasteArgs = (x, y, displayID)
            return true
        }
        hostReject.nativeFileDrag = NativeFileDrag(
            hasPostEventAccess: { true },
            displayBoundsProvider: { _ in CGRect(x: 0, y: 0, width: 1440, height: 900) },
            primaryDisplayHeightProvider: { 900 },
            executor: { _, _, _ in .init(outcome: .rejected) }
        )

        let rejectResp = await hostReject.handle(req)
        XCTAssertEqual(rejectResp.status, 200)
        let rejectJSON = try JSONObject.decode(rejectResp.body)
        XCTAssertEqual(rejectJSON["dropped"] as? Bool, false)
        XCTAssertEqual(rejectJSON["pasted"] as? Bool, true)
        XCTAssertEqual(pasteArgs?.0 ?? -1, 0.42, accuracy: 0.0001)
        XCTAssertEqual(pasteArgs?.1 ?? -1, 0.68, accuracy: 0.0001)
        XCTAssertEqual(pasteArgs?.2, CGMainDisplayID())
        let pastedURLs = pb.readObjects(forClasses: [NSURL.self]) as? [URL] ?? []
        XCTAssertEqual(
            pastedURLs.map { $0.resolvingSymlinksInPath().path },
            [testFileURL.resolvingSymlinksInPath().path]
        )

        // 3. Indeterminate native drag returns pending=true without touching pasteboard or invoking pasteAtAction.
        pb.clearContents()
        pb.setString(sentinel, forType: .string)
        let hostPending = HostController()
        hostPending.transfer.pasteboard = pb
        var pendingPasteCalled = false
        hostPending.pasteAtAction = { _, _, _, _ in
            pendingPasteCalled = true
            return true
        }
        hostPending.nativeFileDrag = NativeFileDrag(
            hasPostEventAccess: { true },
            displayBoundsProvider: { _ in CGRect(x: 0, y: 0, width: 1440, height: 900) },
            primaryDisplayHeightProvider: { 900 },
            executor: { _, _, _ in .init(outcome: .indeterminate) }
        )

        let pendingResp = await hostPending.handle(req)
        XCTAssertEqual(pendingResp.status, 200)
        let pendingJSON = try JSONObject.decode(pendingResp.body)
        XCTAssertEqual(pendingJSON["pasted"] as? Bool, false)
        XCTAssertEqual(pendingJSON["dropped"] as? Bool, false)
        XCTAssertEqual(pendingJSON["pending"] as? Bool, true)
        XCTAssertFalse(pendingPasteCalled)
        XCTAssertEqual(pb.string(forType: .string), sentinel)
    }
}
