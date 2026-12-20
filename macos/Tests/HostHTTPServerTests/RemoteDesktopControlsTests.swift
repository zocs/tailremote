import Foundation
import XCTest
@testable import TailRemote

final class RemoteDesktopControlsTests: XCTestCase {
    func testCustomTokenValidationAndExactComparison() {
        XCTAssertTrue(DirectNetworkConfig.isCustomToken("Ab_1-cD9"))
        XCTAssertTrue(DirectNetworkConfig.isCustomToken(String(repeating: "x", count: 64)))
        for invalid in ["short", String(repeating: "x", count: 65), "abcdefgh ", "ébcdefghi", "abcd/efgh"] {
            XCTAssertFalse(DirectNetworkConfig.isCustomToken(invalid))
        }
        XCTAssertTrue(DirectNetworkConfig.tokenMatches("Ab_1-cD9", expected: "Ab_1-cD9"))
        XCTAssertFalse(DirectNetworkConfig.tokenMatches("ab_1-cd9", expected: "Ab_1-cD9"))
        XCTAssertFalse(DirectNetworkConfig.tokenMatches(" Ab_1-cD9 ", expected: "Ab_1-cD9"))
    }

    func testCaptureSizeOmissionClearAndValidation() throws {
        XCTAssertFalse(try CaptureSizeUpdate.parse([:]).changed)
        let clear = try CaptureSizeUpdate.parse(["maxWidth": NSNull(), "maxHeight": NSNull()])
        XCTAssertTrue(clear.changed)
        XCTAssertNil(clear.size)
        let cap = try CaptureSizeUpdate.parse(["maxWidth": 1920, "maxHeight": 1080])
        XCTAssertEqual(cap.size?.width, 1920)
        XCTAssertEqual(cap.size?.height, 1080)
        let invalidSizes: [[String: Any]] = [["maxWidth": 1920], ["maxWidth": NSNull(), "maxHeight": 1080], ["maxWidth": 319, "maxHeight": 1080], ["maxWidth": 1920, "maxHeight": 16385], ["maxWidth": true, "maxHeight": 1080]]
        for invalid in invalidSizes {
            XCTAssertThrowsError(try CaptureSizeUpdate.parse(invalid))
        }
    }

    @MainActor
    func testRemoteCannotChangeHostSharingOrToken() async {
        let host = HostController()
        for path in ["/api/sharing", "/api/direct"] {
            let result = await host.handle(HostRequest(method: "POST", path: path, body: Data("{\"viewOnly\":false,\"token\":\"Ab_1-cD9\"}".utf8), local: false, direct: true, directToken: nil, clientIP: "203.0.113.5", hostHeader: "192.168.1.10:7444"))
            XCTAssertEqual(result.status, 403)
        }
    }
}
