import SwiftUI

// Shows a Madi app with the controls of iOS. The app says what there is, and here is what each word becomes
@main
struct MadiApp: App {
    @State private var madi = Madi()

    var body: some Scene {
        WindowGroup {
            ScreenView().environment(madi)
        }
    }
}

struct ScreenView: View {
    @Environment(Madi.self) private var madi
    @State private var isOpening = false

    var body: some View {
        let screen = madi.screen, sheet = screen?.all("sheet").first

        NavigationStack {
            Form {
                PartsView(parts: screen?.all("group") ?? [])
            }
            .navigationTitle(screen?.title ?? "")
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Menu("Recording", systemImage: "ellipsis.circle") {
                        ShareLink("Share recording", item: madi.recording)
                        Button("Open recording", systemImage: "folder") { isOpening = true }
                        Button("Start over", systemImage: "arrow.counterclockwise") { madi.startOver() }
                    }
                }
                ToolbarItemGroup(placement: .primaryAction) {
                    ForEach(Array((screen?.all("button") ?? []).enumerated()), id: \.offset) { _, button in
                        Button(button.label ?? "") { madi.press(button.does) }
                    }
                }
            }
            .problem(isHere: sheet == nil)
            .fileImporter(isPresented: $isOpening, allowedContentTypes: [.data]) { result in
                if case .success(let file) = result { madi.open(file) }
            }
        }
        // Pulling the sheet down is the same as its cancel button. iOS also says that it's gone when the program closed it
        .sheet(isPresented: Binding(get: { sheet != nil }, set: { if !$0 { madi.press(madi.screen?.all("sheet").first?.close) } })) {
            if let sheet = madi.sheet {
                SheetView(sheet: sheet)
            }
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
            TextField(label, text: entered)
                .keyboardType(part.kind == "number" ? .decimalPad : .default)
                .submitLabel(part.kind == "search" ? .search : .done)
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

// Removing is a swipe, as in other lists on a phone
struct ItemView: View {
    @Environment(Madi.self) private var madi
    let item: Part

    var body: some View {
        Button { madi.press(item.press) } label: {
            HStack {
                if let done = item.done {
                    Image(systemName: done ? "checkmark.circle.fill" : "circle")
                        .foregroundStyle(done ? Color.accentColor : .secondary)
                        .accessibilityHidden(true)
                }

                Text(item.label ?? "")
                    .strikethrough(item.done == true)
                    .foregroundStyle(item.done == true ? Color.secondary : Color.primary)
                Spacer()
                Text(item.note ?? "").foregroundStyle(.secondary)
            }
        }
        .disabled(item.press == nil)
        .accessibilityAddTraits(item.done == true ? .isSelected : [])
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
