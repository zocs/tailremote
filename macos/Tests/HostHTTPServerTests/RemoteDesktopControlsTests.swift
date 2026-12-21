import Foundation
import XCTest
@testable import TailRemote

final class RemoteDesktopControlsTests: XCTestCase {
    func testWeakTokenOptInAndNoCompositionRequirement() throws {
        let original = DirectNetworkConfig(enabled: true, token: "A3K9M7")
        XCTAssertFalse(original.allowWeakToken)
        XCTAssertThrowsError(try original.updatingToken(allowWeakToken: nil, token: "1234", rotateToken: false))
        let weak = try original.updatingToken(allowWeakToken: true, token: "1234", rotateToken: false)
        XCTAssertEqual(weak.token, "1234")
        XCTAssertTrue(weak.allowWeakToken)
        XCTAssertTrue(weak.tokenIsCustom)
        XCTAssertFalse(DirectNetworkConfig.isCustomToken("123", allowWeakToken: true))
        XCTAssertTrue(DirectNetworkConfig.isCustomToken("abcd", allowWeakToken: true))
        XCTAssertTrue(DirectNetworkConfig.isCustomToken("12345678"))
        XCTAssertTrue(DirectNetworkConfig.isCustomToken("abcdefgh"))
        XCTAssertEqual(DirectNetworkConfig(dictionary: weak.dictionary), weak)
        XCTAssertThrowsError(try weak.updatingToken(allowWeakToken: false, token: nil, rotateToken: false))
        XCTAssertTrue(weak.allowWeakToken)
        let replacement = try weak.updatingToken(allowWeakToken: false, token: "12345678", rotateToken: false)
        XCTAssertFalse(replacement.allowWeakToken)
        XCTAssertEqual(replacement.token, "12345678")
        let rotated = try weak.updatingToken(allowWeakToken: false, token: nil, rotateToken: true)
        XCTAssertFalse(rotated.allowWeakToken)
        XCTAssertFalse(rotated.tokenIsCustom)
        XCTAssertTrue(DirectNetworkConfig.isShortToken(rotated.token))
    }

    func testCustomSixDigitTokenHasExactAuthenticationAndCopyURL() throws {
        let config = try DirectNetworkConfig(enabled: true).updatingToken(allowWeakToken: true, token: "123456", rotateToken: false)
        XCTAssertTrue(DirectNetworkConfig.tokenMatches("123456", expected: config.token, tokenIsCustom: config.tokenIsCustom))
        for candidate in [" 123456 ", "123-456", "I23456"] {
            XCTAssertFalse(DirectNetworkConfig.tokenMatches(candidate, expected: config.token, tokenIsCustom: config.tokenIsCustom))
        }
        let url = DirectNetwork.shareURL(ip: "192.168.1.10", port: 7444, token: config.token, tokenIsCustom: config.tokenIsCustom)
        XCTAssertEqual(url, "http://192.168.1.10:7444/?token=123456")
        XCTAssertEqual(DirectNetwork.qrURL(ip: "192.168.1.10", port: 7444, token: config.token, tokenIsCustom: config.tokenIsCustom), url)
        XCTAssertFalse(url.contains("│"))
        XCTAssertFalse(url.contains(" "))
    }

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
