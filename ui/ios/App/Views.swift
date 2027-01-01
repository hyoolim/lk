import Charts
import SwiftUI

// Shows a Madi app with the controls of iOS. The app says what there is, and here is what each word becomes
@main
struct MadiApp: App {
    @Environment(\.scenePhase) private var phase
    @State private var madi = Madi()

    var body: some Scene {
        WindowGroup {
            AppView().environment(madi)
                .onReceive(NotificationCenter.default.publisher(for: .NSCalendarDayChanged).receive(on: RunLoop.main)) { _ in madi.tellDay() }
        }
        .onChange(of: phase) { if phase == .active { madi.tellDay() } }
    }
}

// The names that Apple has for the pictures of tabs
let symbols = [
    "home": "house", "list": "list.bullet", "today": "checkmark.circle", "calendar": "calendar", "chart": "chart.bar",
    "search": "magnifyingglass", "person": "person", "settings": "gearshape",
    "food": "fork.knife", "cart": "cart",
]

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
        case "section":
            SectionView(section: part)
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
        case "spacer":
            Spacer()
        case "image":
            PictureView(address: part.address ?? "")
                .frame(maxWidth: .infinity).frame(height: 280).clipped()
                .listRowInsets(EdgeInsets())
                .accessibilityElement().accessibilityLabel(label).accessibilityAddTraits(.isImage)
        case "text":
            Text(part.words ?? "")
                .fontWeight(part.kind == "strong" ? .semibold : nil)
                .foregroundStyle(part.kind == "problem" ? .red : part.kind == "note" ? .secondary : .primary)
        case "button":
            ButtonView(button: part)
        case "field":
            if let least = part.min {
                StepperView(part: part, range: least...max(least, Int(part.max ?? 0)), text: entered)
            } else if part.kind == "date" {
                DatePicker(
                    label, selection: Binding(get: { Day.date(of: part.value ?? "") }, set: { entered.wrappedValue = Day.text(of: $0) }),
                    displayedComponents: .date)
            } else if part.kind == "time" {
                DatePicker(
                    label, selection: Binding(get: { Day.time(of: part.value ?? "") }, set: { entered.wrappedValue = Day.clock(of: $0) }),
                    displayedComponents: .hourAndMinute)
            } else {
                FieldView(part: part, text: entered)
            }
        case "slider":
            SliderView(part: part, text: entered)
        case "calendar":
            CalendarView(marked: Set(part.marked ?? []), day: entered).accessibilityLabel(label)
        case "progress":
            if part.entry == nil { WaitView(label: label) } else { AmountView(part: part) }
        case "chart":
            ChartView(chart: part)
        case "drawing":
            DrawingView(drawing: part)
        case "select":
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

// Some ask before they do it. Only a yes gets to the program, and into the recording
struct ButtonView: View {
    @Environment(Madi.self) private var madi
    @State private var isAsking = false
    let button: Part

    var body: some View {
        let label = button.label ?? "", asks = button.confirm ?? "", role: ButtonRole? = button.kind == "danger" ? .destructive : nil

        Button(label, role: role) {
            if asks.isEmpty { madi.press(button.does) } else { isAsking = true }
        }
        .alert("\(label)?", isPresented: $isAsking) {
            Button(label, role: role) { madi.press(button.does) }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text(asks)
        }
    }
}

struct StepperView: View {
    let part: Part, range: ClosedRange<Int>
    @Binding var text: String

    var body: some View {
        Stepper(value: Binding(get: { Int(text) ?? range.lowerBound }, set: { text = String($0) }), in: range) {
            LabeledContent(part.label ?? "") { Text(text).monospacedDigit() }
        }
    }
}

// For when about right is enough. With few steps, iOS stops at each one
struct SliderView: View {
    let part: Part
    @Binding var text: String

    var body: some View {
        let least = Double(part.min ?? 0), most = max(part.max ?? 100, least + 1), label = part.label ?? ""
        let value = Binding(get: { min(max(Double(text) ?? least, least), most) }, set: { text = String(Int($0.rounded())) })

        VStack(alignment: .leading) {
            LabeledContent(label) { Text(text).monospacedDigit() }.accessibilityHidden(true)

            if most - least > 10 {
                Slider(value: value, in: least...most) { Text(label) }
            } else {
                Slider(value: value, in: least...most, step: 1) { Text(label) }
            }
        }
    }
}

// Something takes a while, and nobody knows how long
struct WaitView: View {
    let label: String

    var body: some View {
        HStack(spacing: 12) {
            // In a list, iOS stops turning it once it was out of sight. A new one turns
            ProgressView().id(UUID())
            Text(label).foregroundStyle(.secondary)
        }
        .accessibilityElement(children: .combine)
    }
}

// Pictures aren't in a recording, and only come from the sites that the app may use
struct PictureView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.displayScale) private var scale
    @State private var picture: UIImage?
    let address: String

    var body: some View {
        // The picture fills what's there, and doesn't make it bigger
        GeometryReader { place in
            Color.secondary.opacity(0.15)
                .overlay {
                    if let picture { Image(uiImage: picture).resizable().scaledToFill() }
                }
                .task(id: "\(place.size) \(address)") {
                    // It has no size until it's on the screen
                    if place.size.width > 0 { picture = await madi.web.picture(at: address, for: place.size, scale: scale) }
                }
        }
    }
}

// When the last line gets on the screen, there can be more. A new last line is another end
struct SectionView: View {
    @Environment(Madi.self) private var madi
    let section: Part

    var body: some View {
        let parts = section.parts ?? [], last = parts.count - 1

        Section(section.title ?? "") {
            ForEach(Array(parts.enumerated()).map { (key: $1.key($0), at: $0, part: $1) }, id: \.key) { key, at, part in
                PartView(part: part).task(id: at == last && section.more != nil ? "\(at) \(key)" : nil) {
                    if at == last { madi.press(section.more) }
                }
            }
        }
    }
}

// iOS has nothing for a message that goes away by itself, so this is one that looks like it
struct ToastView: View {
    @Environment(Madi.self) private var madi
    let toast: Part.Toast

    var body: some View {
        HStack(spacing: 16) {
            Text(toast.words)

            if let label = toast.label {
                Button(label) { madi.pressToast() }.fontWeight(.semibold)
            }
        }
        .padding(.horizontal, 20)
        .padding(.vertical, 14)
        .background(.regularMaterial, in: .capsule)
        .shadow(color: .black.opacity(0.15), radius: 12, y: 4)
        .padding()
        .transition(.move(edge: .bottom).combined(with: .opacity))
    }
}

struct AmountView: View {
    let part: Part

    var body: some View {
        let amount = part.amount ?? 0, most = max(part.max ?? 1, 0.000001)

        VStack(spacing: 8) {
            LabeledContent(part.label ?? "", value: "\(amount.formatted()) of \((part.max ?? 0).formatted())")
            ProgressView(value: min(max(amount, 0), most), total: most)
        }
        .padding(.vertical, 4)
        .accessibilityElement(children: .combine)
    }
}

// Two points can have the same label, so their places keep them apart
struct ChartView: View {
    let chart: Part

    var body: some View {
        let points = Array((chart.parts ?? []).enumerated())
        let most = max(chart.max ?? points.map { $0.element.amount ?? 0 }.max() ?? 0, 1)

        VStack(alignment: .leading, spacing: 12) {
            Text(chart.label ?? "").font(.subheadline).foregroundStyle(.secondary)

            Chart(points, id: \.offset) { at, point in
                let x = PlottableValue.value("When", String(at)), y = PlottableValue.value("Amount", point.amount ?? 0)

                Plot {
                    if chart.kind == "line" {
                        LineMark(x: x, y: y)
                        PointMark(x: x, y: y)
                    } else {
                        BarMark(x: x, y: y, width: .ratio(0.5)).cornerRadius(4)
                    }
                }
                .accessibilityLabel(point.label ?? "")
                .accessibilityValue((point.amount ?? 0).formatted())
            }
            .chartYScale(domain: 0...most)
            .chartYAxis { AxisMarks(values: .automatic(desiredCount: 3)) }
            .chartXAxis {
                // All of them don't fit on a phone, and the last one matters most
                AxisMarks(values: points.map(\.offset).filter { (points.count - 1 - $0) % 2 == 0 }.map { String($0) }) { mark in
                    AxisValueLabel { Text(mark.as(String.self).flatMap { Int($0) }.map { points[$0].element.label ?? "" } ?? "").fixedSize() }
                }
            }
            .frame(height: 160)
        }
        .padding(.vertical, 4)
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
