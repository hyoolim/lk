import SwiftUI

// Shows a Madi app with the controls of iOS. The app says what there is, and here is what each word becomes
@main
struct MadiApp: App {
    @State private var madi = Madi()

    var body: some Scene {
        WindowGroup {
            AppView().environment(madi)
        }
    }
}

// An iPhone shows one screen at a time. An iPad has room for the first one next to the others
struct AppView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.horizontalSizeClass) private var width

    var body: some View {
        Group {
            if width == .regular {
                NavigationSplitView {
                    ScreenView(at: 0).navigationSplitViewColumnWidth(min: 320, ideal: 380)
                } detail: {
                    if madi.screens.count > 1 {
                        stack(from: 1)
                    } else {
                        ContentUnavailableView("Nothing is open", systemImage: "sidebar.left")
                    }
                }
                .navigationSplitViewStyle(.balanced)
            } else {
                stack(from: 0)
            }
        }
        // Pulling the sheet down is the same as its cancel button. iOS also says that it's gone when the program closed it
        .sheet(isPresented: Binding(get: { madi.sheet != nil }, set: { if !$0 { madi.press(madi.sheet?.close) } })) {
            if let sheet = madi.latestSheet {
                SheetView(sheet: sheet)
            }
        }
    }

    // The path has the places of the screens after the first one. When iOS goes back, so does the program
    private func stack(from first: Int) -> some View {
        let path = Binding(
            get: { Array(madi.screens.indices.dropFirst(first + 1)) },
            set: { madi.goBack(to: first + 1 + $0.count) })

        return NavigationStack(path: path) {
            ScreenView(at: first).navigationDestination(for: Int.self) { ScreenView(at: $0) }
        }
    }
}

struct ScreenView: View {
    @Environment(Madi.self) private var madi
    @State private var isOpening = false
    let at: Int

    var body: some View {
        let screen = madi.latest.indices.contains(at) ? madi.latest[at] : nil

        Form {
            PartsView(parts: (screen?.parts ?? []).filter { ["group", "form"].contains($0.word) })
        }
        .navigationTitle(screen?.title ?? "")
        .navigationBarTitleDisplayMode(at == 0 ? .large : .inline)
        .toolbar {
            if at == 0 {
                ToolbarItem(placement: .topBarLeading) {
                    Menu("Recording", systemImage: "ellipsis.circle") {
                        ShareLink("Share recording", item: madi.recording)
                        Button("Open recording", systemImage: "folder") { isOpening = true }
                        Button("Start over", systemImage: "arrow.counterclockwise") { madi.startOver() }
                    }
                }
            }

            ToolbarItemGroup(placement: .primaryAction) {
                ForEach(Array((screen?.all("button") ?? []).enumerated()), id: \.offset) { _, button in
                    Button(button.label ?? "") { madi.press(button.does) }
                }
            }
        }
        // Only one of what's there can say it
        .problem(isHere: madi.sheet == nil && at == madi.screens.count - 1)
        .fileImporter(isPresented: $isOpening, allowedContentTypes: [.data]) { result in
            if case .success(let file) = result { madi.open(file) }
        }
    }
}

// A task of its own. iOS puts what ends it at the top
struct SheetView: View {
    @Environment(Madi.self) private var madi
    let sheet: Part

    var body: some View {
        let form = sheet.all("form").first

        NavigationStack {
            Form {
                PartsView(parts: (form?.parts ?? []).filter { $0.word != "submit" })
            }
            .onSubmit { madi.press(form?.does) }
            .navigationTitle(sheet.title ?? "")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { madi.press(sheet.close) }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(form?.all("submit").first?.label ?? "Done") { madi.press(form?.does) }
                }
            }
            .problem(isHere: true)
        }
        .presentationDetents([.medium, .large])
    }
}

struct PartsView: View {
    let parts: [Part]

    var body: some View {
        ForEach(Array(parts.enumerated()).map { (key: $1.key($0), part: $1) }, id: \.key) { PartView(part: $0.part) }
    }
}

struct PartView: View {
    @Environment(Madi.self) private var madi
    let part: Part

    private var entered: Binding<String> {
        // iOS also sets what's there already, which isn't something that anyone did
        Binding(get: { part.value ?? "" }, set: { if $0 != part.value { madi.enter(part.box, $0) } })
    }

    var body: some View {
        let label = part.label ?? ""

        switch part.word {
        case "group":
            Section(part.title ?? "") { PartsView(parts: part.parts ?? []) }
        case "form":
            // A sheet has the button at the top, see above
            Section {
                PartsView(parts: part.parts ?? []).onSubmit { madi.press(part.does) }
            }
            .environment(\.formDoes, part.does)
        case "submit":
            SubmitView(label: label)
        case "row":
            HStack { PartsView(parts: part.parts ?? []) }
        case "space":
            Spacer()
        case "text":
            Text(part.words ?? "")
                .fontWeight(part.kind == "strong" ? .semibold : nil)
                .foregroundStyle(part.kind == "problem" ? .red : part.kind == "note" ? .secondary : .primary)
        case "button":
            Button(label, role: part.kind == "danger" ? .destructive : nil) { madi.press(part.does) }
        case "field":
            FieldView(part: part, text: entered)
        case "choice":
            Picker(label, selection: entered) {
                ForEach(part.options ?? [], id: \.self) { Text($0) }
            }
        case "switch":
            Toggle(label, isOn: Binding(get: { part.value == "yes" }, set: { madi.enter(part.box, $0 ? "yes" : "") }))
        case "item":
            ItemView(item: part)
        default:
            Text("This app is too old to show \(part.word)").foregroundStyle(.secondary)
        }
    }
}

extension EnvironmentValues {
    // What the form around a button does
    @Entry var formDoes: String?
}

struct SubmitView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.formDoes) private var does
    let label: String

    var body: some View {
        Button(label) { madi.press(does) }.fontWeight(.semibold)
    }
}

// An empty field shows its label. One that starts with something needs it next to that, as in Contacts
struct FieldView: View {
    let part: Part
    @Binding var text: String

    var body: some View {
        LabeledContent(part.label ?? "") {
            TextField(part.label ?? "", text: $text, prompt: Text(""))
                .multilineTextAlignment(.trailing)
                .keyboardType(part.kind == "number" ? .decimalPad : .default)
                .submitLabel(part.kind == "search" ? .search : .done)
        }
    }
}

// The circle ticks it off, and the rest of the line opens it. If there's nothing to open, the whole line does the same.
// Removing is a swipe, as in other lists on a phone
struct ItemView: View {
    @Environment(Madi.self) private var madi
    let item: Part

    private var circle: some View {
        Image(systemName: item.done == true ? "checkmark.circle.fill" : "circle")
            .imageScale(.large)
            .foregroundStyle(item.done == true ? Color.accentColor : Color.secondary)
    }

    var body: some View {
        HStack(spacing: 12) {
            if item.done != nil, item.open != nil {
                Button { madi.press(item.press) } label: { circle }
                    .accessibilityLabel("Tick \(item.label ?? "")")
                    .accessibilityAddTraits(item.done == true ? .isSelected : [])
            }

            Button { madi.press(item.open ?? item.press) } label: {
                HStack {
                    if item.done != nil, item.open == nil {
                        circle.accessibilityHidden(true)
                    }

                    Text(item.label ?? "")
                        .strikethrough(item.done == true)
                        .foregroundStyle(item.done == true ? Color.secondary : Color.primary)
                    Spacer()

                    if let note = item.note, !note.isEmpty {
                        Text(note).foregroundStyle(Color.secondary)
                    }

                    if item.open != nil {
                        Image(systemName: "chevron.forward")
                            .imageScale(.small)
                            .foregroundStyle(.tertiary)
                            .accessibilityHidden(true)
                    }
                }
                .contentShape(.rect)
            }
            .accessibilityAddTraits(item.done == true && item.open == nil ? .isSelected : [])
            .disabled(item.open == nil && item.press == nil)
        }
        // Without this, a tap anywhere in the line presses both
        .buttonStyle(.borderless)
        .listRowBackground(item.chosen == true ? Color.accentColor.opacity(0.15) : nil)
        .swipeActions {
            if let remove = item.remove {
                Button("Remove", role: .destructive) { madi.press(remove) }
            }
        }
    }
}

extension View {
    // What a rule refused, or what went wrong. The sheet covers the screen, so only one of them shows it
    func problem(isHere: Bool) -> some View {
        modifier(ProblemView(isHere: isHere))
    }
}

struct ProblemView: ViewModifier {
    @Environment(Madi.self) private var madi
    let isHere: Bool

    func body(content: Content) -> some View {
        content.alert(
            madi.problem ?? "",
            isPresented: Binding(get: { isHere && madi.problem != nil }, set: { if !$0 { madi.problem = nil } })
        ) {
            Button("OK") {}
        }
    }
}
