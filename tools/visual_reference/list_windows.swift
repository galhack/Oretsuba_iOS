import CoreGraphics
import Foundation

// List the windows needed to find our own CrossOver reference window:
//   swift tools/visual_reference/list_windows.swift
if let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID)
    as? [[String: Any]] {
    for window in windows {
        let owner = window[kCGWindowOwnerName as String] as? String ?? ""
        let title = window[kCGWindowName as String] as? String ?? ""
        let pid = window[kCGWindowOwnerPID as String] as? Int ?? 0
        let number = window[kCGWindowNumber as String] as? Int ?? 0
        let bounds = window[kCGWindowBounds as String] as? [String: Any] ?? [:]
        if owner.contains("ORE_TUBA") || owner.contains("CrossOver") || owner == "Google Chrome" {
            print("\(number) pid=\(pid) owner=\(owner) title=\(title) bounds=\(bounds)")
        }
    }
}
