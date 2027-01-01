import SwiftUI

// Shows a Madi app with the controls of iOS. The app says what there is, and here is what each word becomes
@main
struct MadiApp: App {
    @Environment(\.scenePhase) private var phase
    @State private var madi = openMadi()

    var body: some Scene {
        WindowGroup {
            AppView().environment(madi)
                .onReceive(NotificationCenter.default.publisher(for: .NSCalendarDayChanged).receive(on: RunLoop.main)) { _ in madi.tellDay() }
        }
        .onChange(of: phase) { if phase == .active { madi.tellDay() } }
    }
}

// An iPhone shows one screen at a time. An iPad has room for the first one next to the others, if anything opens some
struct AppView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.horizontalSizeClass) private var width

    private var opensSome: Bool {
        madi.screens.count > 1 || (madi.screens.first?.all("section") ?? []).contains { $0.all("item").contains { $0.open != nil } }
    }

    // The program only says what's in the chosen tab
    private var chosen: Binding<String> {
        let now = madi.tabs.first { $0.selected == true }?.does ?? ""

        return Binding(get: { now }, set: { if $0 != now { madi.press($0) } })
    }

    var body: some View {
        Group {
            if madi.tabs.isEmpty {
                screens
            } else {
                TabView(selection: chosen) {
                    ForEach(madi.tabs, id: \.does) { tab in
                        Tab(tab.title ?? "", systemImage: symbols[tab.icon ?? ""] ?? "circle", value: tab.does ?? "") {
                            if tab.selected == true { screens }
                        }
                    }
                }
            }
        }
        // Pulling the sheet down is the same as its cancel button. iOS also says that it's gone when the program closed it
        .sheet(isPresented: Binding(get: { madi.sheet != nil }, set: { if !$0 { madi.press(madi.sheet?.close) } })) {
            if let sheet = madi.latestSheet {
                SheetView(sheet: sheet)
            }
        }
    }

    private var screens: some View {
        Group {
            if width == .regular, opensSome {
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
            PartsView(parts: (screen?.parts ?? []).filter { ["section", "form"].contains($0.word) })
        }
        .navigationTitle(screen?.all("tab").first { $0.selected == true }?.title ?? screen?.title ?? "")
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
                    ButtonView(button: button)
                }
            }
        }
        .overlay(alignment: .bottom) {
            if at == madi.screens.count - 1, let toast = madi.toast { ToastView(toast: toast) }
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

// The calendar of iOS can only mark days in UIKit. Which month is there isn't in the recording, like how far someone
// scrolled
struct CalendarView: UIViewRepresentable {
    let marked: Set<String>
    @Binding var day: String

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    func makeUIView(context: Context) -> UICalendarView {
        let view = UICalendarView()

        view.calendar = Day.calendar
        view.delegate = context.coordinator
        view.selectionBehavior = UICalendarSelectionSingleDate(delegate: context.coordinator)
        view.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        return view
    }

    func updateUIView(_ view: UICalendarView, context: Context) {
        let before = context.coordinator.shown

        context.coordinator.shown = self

        if let selection = view.selectionBehavior as? UICalendarSelectionSingleDate,
           selection.selectedDate.map({ Day.text(of: $0) }) != day {
            selection.setSelected(Day.parts(of: day), animated: false)
            view.visibleDateComponents = Day.parts(of: day)
        }

        let changed = before.marked.symmetricDifference(marked)

        if !changed.isEmpty {
            view.reloadDecorations(forDateComponents: changed.map { Day.parts(of: $0) }, animated: true)
        }
    }

    func sizeThatFits(_ proposal: ProposedViewSize, uiView: UICalendarView, context: Context) -> CGSize? {
        guard let width = proposal.width, width.isFinite, width > 0 else { return nil }

        let size = uiView.systemLayoutSizeFitting(
            CGSize(width: width, height: 0), withHorizontalFittingPriority: .required, verticalFittingPriority: .fittingSizeLevel)

        return CGSize(width: width, height: size.height)
    }

    final class Coordinator: NSObject, UICalendarViewDelegate, UICalendarSelectionSingleDateDelegate {
        var shown: CalendarView

        init(_ shown: CalendarView) { self.shown = shown }

        func calendarView(_ view: UICalendarView, decorationFor parts: DateComponents) -> UICalendarView.Decoration? {
            shown.marked.contains(Day.text(of: parts)) ? .default(color: view.tintColor, size: .small) : nil
        }

        // One day is always chosen
        func dateSelection(_ selection: UICalendarSelectionSingleDate, canSelectDate parts: DateComponents?) -> Bool { parts != nil }

        func dateSelection(_ selection: UICalendarSelectionSingleDate, didSelectDate parts: DateComponents?) {
            if let parts { shown.day = Day.text(of: parts) }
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

                    if let image = item.image, !image.isEmpty {
                        PictureView(address: image).frame(width: 48, height: 48).clipShape(.rect(cornerRadius: 8)).accessibilityHidden(true)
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
        .listRowBackground(item.selected == true ? Color.accentColor.opacity(0.15) : nil)
        .swipeActions {
            if let remove = item.remove {
                Button("Remove", role: .destructive) { madi.press(remove) }
            }
        }
    }
}
