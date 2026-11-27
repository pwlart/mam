import SwiftUI

enum ConsoleStyle {
    static let background = Color(red: 0.065, green: 0.073, blue: 0.09)
    static let panel = Color(red: 0.09, green: 0.10, blue: 0.12)
    static let pink = Color(red: 0.93, green: 0.22, blue: 0.65)
    static let blue = Color(red: 0.18, green: 0.70, blue: 0.96)
}

struct ConsoleCard<Content: View>: View {
    let number: String
    let title: String
    private let content: Content

    init(_ number: String, _ title: String, @ViewBuilder content: () -> Content) {
        self.number = number
        self.title = title
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 17) {
            HStack(spacing: 10) {
                Text(number).foregroundStyle(ConsoleStyle.pink).font(.system(size: 10, design: .monospaced))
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

struct ConsoleHeaderView: View {
    @ObservedObject var model: ConsoleModel
    let consoleBuild: BuildIdentity

    var body: some View {
        HStack(alignment: .center) {
            VStack(alignment: .leading, spacing: 4) {
                Text("MAM").font(.system(size: 42, weight: .black, design: .rounded)).tracking(-2)
                Text("PLAY / SHAPE / EXPLORE")
                    .font(.system(size: 11, weight: .medium, design: .monospaced)).tracking(2).foregroundStyle(ConsoleStyle.blue)
            }
            Spacer()
            VStack(alignment: .trailing, spacing: 7) {
                Text("LIVE CONSOLE").font(.system(size: 11, weight: .semibold, design: .monospaced)).tracking(1.5)
                Text("Acid + Poly · Community preview").font(.caption).foregroundStyle(.secondary)
                Text("Console  " + consoleBuild.label)
                    .font(.system(size: 10, design: .monospaced)).textSelection(.enabled)
                    .help(consoleBuild.gitRevision)
                Text("Core     " + (model.coreBuild?.label ?? "Loading identity…"))
                    .font(.system(size: 10, design: .monospaced)).textSelection(.enabled)
                    .help(model.coreBuild?.gitRevision ?? "Core identity unavailable")
            }
        }
    }
}
