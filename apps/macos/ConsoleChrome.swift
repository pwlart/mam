import SwiftUI

enum ConsoleStyle {
    static let background = Color(red: 0.065, green: 0.073, blue: 0.09)
    static let panel = Color(red: 0.09, green: 0.10, blue: 0.12)
    static let pink = Color(red: 0.93, green: 0.22, blue: 0.65)
    static let blue = Color(red: 0.18, green: 0.70, blue: 0.96)
}

struct ConsoleCard<Content: View>: View {
    let title: String
    private let content: Content

    init(_ title: String, @ViewBuilder content: () -> Content) {
        self.title = title
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 17) {
            HStack(spacing: 10) {
                Text(title).font(.system(size: 13, weight: .semibold))
                Spacer()
            }
            content
        }
        .padding(18).frame(maxWidth: .infinity, alignment: .leading)
        .background(ConsoleStyle.panel, in: RoundedRectangle(cornerRadius: 8))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(.white.opacity(0.07), lineWidth: 1))
    }
}
