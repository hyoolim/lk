import Charts
import SwiftUI

// The names that Apple has for the pictures of tabs
let symbols = [
    "home": "house", "list": "list.bullet", "today": "checkmark.circle", "calendar": "calendar", "chart": "chart.bar",
    "search": "magnifyingglass", "person": "person", "settings": "gearshape",
    "food": "fork.knife", "cart": "cart",
]

// The screens of an app with the controls of Apple. This is what's the same on all of its devices, see ui/ios and ui/mac
struct PartsView: View {
    let parts: [Part]

    var body: some View {
        ForEach(Array(parts.enumerated()).map { (key: $1.key($0), part: $1) }, id: \.key) { PartView(part: $0.part) }
    }
}

#if os(macOS)
private let pictureHeight = 200.0
#else
private let pictureHeight = 280.0
#endif

struct PartView: View {
    @Environment(Madi.self) private var madi
    let part: Part

    private var entered: Binding<String> {
        // SwiftUI also sets what's there already, which isn't something that anyone did
        Binding(get: { part.value ?? "" }, set: { if $0 != part.value { madi.enter(part.box, $0) } })
    }

    var body: some View {
        let label = part.label ?? ""

        switch part.word {
        case "section":
            SectionView(section: part)
        case "form":
            // A sheet has the button in a place of its own, see SheetView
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
                .frame(maxWidth: .infinity).frame(height: pictureHeight).clipped()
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

// What the form around a button does. @Entry would be shorter, but needs more than the command line tools of Apple
private struct FormDoes: EnvironmentKey {
    static let defaultValue: String? = nil
}

extension EnvironmentValues {
    var formDoes: String? {
        get { self[FormDoes.self] }
        set { self[FormDoes.self] = newValue }
    }
}

// Some ask before they do it. Only a yes gets to the program, and into the recording
struct ButtonView: View {
    @Environment(Madi.self) private var madi
    @State private var isAsking = false
    let button: Part

    var body: some View {
        let label = button.label ?? "", asks = button.confirm ?? "", role: ButtonRole? = button.kind == "danger" ? .destructive : nil

        Button(role: role) {
            if asks.isEmpty { madi.press(button.does) } else { isAsking = true }
        } label: {
            #if os(macOS)
            // Otherwise it looks like any other
            Text(label).foregroundStyle(role == nil ? AnyShapeStyle(.primary) : AnyShapeStyle(.red))
            #else
            Text(label)
            #endif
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
        let number = Binding(get: { Int(text) ?? range.lowerBound }, set: { text = String($0) })

        #if os(macOS)
        LabeledContent(part.label ?? "") {
            HStack {
                Text(text).monospacedDigit()
                Stepper(part.label ?? "", value: number, in: range).labelsHidden()
            }
        }
        #else
        Stepper(value: number, in: range) {
            LabeledContent(part.label ?? "") { Text(text).monospacedDigit() }
        }
        #endif
    }
}

// For when about right is enough. With few steps, it stops at each one
struct SliderView: View {
    let part: Part
    @Binding var text: String

    var body: some View {
        let least = Double(part.min ?? 0), most = max(part.max ?? 100, least + 1), label = part.label ?? ""
        let value = Binding(get: { min(max(Double(text) ?? least, least), most) }, set: { text = String(Int($0.rounded())) })

        VStack(alignment: .leading) {
            LabeledContent(label) { Text(text).monospacedDigit() }.accessibilityHidden(true)

            Group {
                if most - least > 10 {
                    Slider(value: value, in: least...most) { Text(label) }
                } else {
                    Slider(value: value, in: least...most, step: 1) { Text(label) }
                }
            }
            .labelsHidden()
        }
    }
}

// Something takes a while, and nobody knows how long
struct WaitView: View {
    let label: String

    #if os(macOS)
    private let small = ControlSize.small
    #else
    private let small = ControlSize.regular
    #endif

    var body: some View {
        HStack(spacing: 12) {
            // In a list, iOS stops turning it once it was out of sight. A new one turns
            ProgressView().controlSize(small).id(UUID())
            Text(label).foregroundStyle(.secondary)
        }
        .accessibilityElement(children: .combine)
    }
}

// Pictures aren't in a recording, and only come from the sites that the app may use
struct PictureView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.displayScale) private var scale
    @State private var picture: CGImage?
    let address: String

    var body: some View {
        // The picture fills what's there, and doesn't make it bigger
        GeometryReader { place in
            Color.secondary.opacity(0.15)
                .overlay {
                    if let picture { Image(decorative: picture, scale: 1).resizable().scaledToFill() }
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
                PartView(part: part).modifier(EndView(id: at == last && section.more != nil ? "\(at) \(key)" : nil, more: section.more))
            }
        }
    }
}

// Asks for more once it's on the screen, if it has an id
struct EndView: ViewModifier {
    @Environment(Madi.self) private var madi
    let id, more: String?

    func body(content: Content) -> some View {
        #if os(macOS)
        // A Mac makes all lines of a form at once, also those that nobody sees yet
        if let id {
            content.onScrollVisibilityChange(threshold: 0.1) { if $0 { madi.press(more) } }.id(id)
        } else {
            content
        }
        #else
        content.task(id: id) { if id != nil { madi.press(more) } }
        #endif
    }
}

// Apple has nothing for a message that goes away by itself, so this is one that looks like it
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
        #if os(macOS)
        // A form on a Mac would put the text of a field at its right
        LabeledContent(part.label ?? "") {
            TextField(part.label ?? "", text: $text, prompt: part.kind == "search" ? Text("Search") : nil)
                .labelsHidden()
                .textFieldStyle(.roundedBorder)
                .multilineTextAlignment(.leading)
        }
        #else
        LabeledContent(part.label ?? "") {
            TextField(part.label ?? "", text: $text, prompt: Text(""))
                .multilineTextAlignment(.trailing)
                .keyboardType(part.kind == "number" ? .decimalPad : .default)
                .submitLabel(part.kind == "search" ? .search : .done)
        }
        #endif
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
