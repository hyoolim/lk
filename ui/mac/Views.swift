import SwiftUI

// Tabs are in a sidebar. What's opened from a screen is next to it, and the person decides how wide each is
struct AppView: View {
    @Environment(Madi.self) private var madi

    var body: some View {
        let tabs = madi.tabs, now = tabs.first { $0.selected == true }

        Group {
            if tabs.isEmpty {
                screens
            } else {
                NavigationSplitView {
                    // The program only says what's in the chosen tab. A tag that could be nil isn't what the list selects,
                    // and pressing it would do nothing
                    List(selection: Binding(get: { now?.does }, set: { if $0 != now?.does { madi.press($0) } })) {
                        ForEach(tabs, id: \.does) { tab in
                            Label(tab.title ?? "", systemImage: symbols[tab.icon ?? ""] ?? "circle").tag(tab.does ?? "")
                        }
                    }
                    .navigationSplitViewColumnWidth(min: 150, ideal: 180, max: 260)
                } detail: {
                    screens
                }
            }
        }
        .navigationTitle(now?.title ?? madi.screens.first?.title ?? "")
        .overlay(alignment: .bottom) { if let toast = madi.toast { ToastView(toast: toast) } }
        // Escape is the same as the cancel button. It also says that it's gone when the program closed it
        .sheet(isPresented: Binding(get: { madi.sheet != nil }, set: { if !$0 { madi.press(madi.sheet?.close) } })) {
            if let sheet = madi.latestSheet { SheetView(sheet: sheet) }
        }
        .problem(isHere: madi.sheet == nil)
    }

    private var screens: some View {
        HSplitView {
            if let first = madi.screens.first {
                // Another tab starts at its top
                ScreenView(screen: searched == nil ? first : first.withoutSearch).id(madi.tabs.first { $0.selected == true }?.does ?? "")
                    .frame(minWidth: 300, maxWidth: .infinity, maxHeight: .infinity)
            }

            if madi.screens.count > 1, let last = madi.screens.last {
                OpenedView(screen: last).id("\(madi.screens.count) \(last.title ?? "")")
                    .frame(minWidth: 300, idealWidth: 400, maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .toolbar {
            ToolbarItemGroup(placement: .primaryAction) {
                ForEach(Array((madi.screens.first?.all("button") ?? []).enumerated()), id: \.offset) { _, button in
                    // A short word would be squeezed into a circle
                    ButtonView(button: button).padding(.horizontal, 6)
                }
            }
        }
        .modifier(SearchView(field: searched))
    }

    // Mac apps have this in the toolbar
    private var searched: Part? {
        (madi.screens.first?.all("section") ?? []).flatMap { $0.all("field") }.first { $0.kind == "search" }
    }
}

extension Part {
    // A section that only had that is gone too
    var withoutSearch: Part {
        var screen = self

        screen.parts = (parts ?? []).compactMap { section in
            guard section.word == "section", section.all("field").contains(where: { $0.kind == "search" }) else { return section }

            var rest = section

            rest.parts = (section.parts ?? []).filter { !($0.word == "field" && $0.kind == "search") }
            return rest.parts!.isEmpty ? nil : rest
        }
        return screen
    }
}

struct SearchView: ViewModifier {
    @Environment(Madi.self) private var madi
    let field: Part?

    func body(content: Content) -> some View {
        if let field {
            content.searchable(
                text: Binding(get: { field.value ?? "" }, set: { if $0 != field.value { madi.enter(field.box, $0) } }),
                placement: .toolbar, prompt: field.label ?? "")
        } else {
            content
        }
    }
}

struct ScreenView: View {
    let screen: Part

    var body: some View {
        Form {
            PartsView(parts: (screen.parts ?? []).filter { ["section", "form"].contains($0.word) })
        }
        .formStyle(.grouped)
    }
}

// A screen that was opened from another one, with its title and the way back. Only the last one is there
struct OpenedView: View {
    @Environment(Madi.self) private var madi
    let screen: Part

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text(screen.title ?? "").font(.title2).fontWeight(.semibold).lineLimit(2).accessibilityAddTraits(.isHeader)
                Spacer()

                ForEach(Array(screen.all("button").enumerated()), id: \.offset) { _, button in ButtonView(button: button) }

                Button(madi.screens.count > 2 ? "Back" : "Close", systemImage: madi.screens.count > 2 ? "chevron.backward" : "xmark") {
                    madi.goBack(to: madi.screens.count - 1)
                }
                .labelStyle(.iconOnly)
                .buttonStyle(.borderless)
                .help(madi.screens.count > 2 ? "Back" : "Close")
            }
            .padding(.horizontal, 20)
            .padding(.top, 14)

            ScreenView(screen: screen)
        }
    }
}

// A Mac has the buttons of a dialog at the bottom, where Return does what it's for and Escape cancels it
struct SheetView: View {
    @Environment(Madi.self) private var madi
    let sheet: Part

    var body: some View {
        let form = sheet.all("form").first

        VStack(alignment: .leading, spacing: 0) {
            Text(sheet.title ?? "").font(.headline).padding([.horizontal, .top], 20).accessibilityAddTraits(.isHeader)

            Form {
                PartsView(parts: (form?.parts ?? []).filter { $0.word != "submit" })
            }
            .formStyle(.grouped)
            .scrollDisabled(true)
            .scrollContentBackground(.hidden)
            .fixedSize(horizontal: false, vertical: true)
        }
        .frame(width: 440)
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button("Cancel") { madi.press(sheet.close) }.keyboardShortcut(.cancelAction)
            }
            ToolbarItem(placement: .confirmationAction) {
                Button(form?.all("submit").first?.label ?? "Done") { madi.press(form?.does) }.keyboardShortcut(.defaultAction)
            }
        }
        .problem(isHere: true)
    }
}

// A checkbox ticks it off, and the rest of the line opens it. Removing is in the menu of the right button, and a
// button that's there while the pointer is on the line
struct ItemView: View {
    @Environment(Madi.self) private var madi
    @State private var isOver = false
    let item: Part

    var body: some View {
        let label = item.label ?? ""

        HStack(spacing: 10) {
            if let done = item.done {
                Toggle(label, isOn: Binding(get: { done }, set: { if $0 != done { madi.press(item.press) } }))
                    .toggleStyle(.checkbox).labelsHidden()
            }

            if let does = item.open ?? item.press {
                Button { madi.press(does) } label: { line.frame(maxWidth: .infinity, minHeight: 26).contentShape(.rect) }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(item.selected == true ? .isSelected : [])
                    .accessibilityHidden(item.open == nil)
            } else {
                line
            }

            if let remove = item.remove {
                Button("Remove \(label)", systemImage: "xmark.circle.fill") { madi.press(remove) }
                    .labelStyle(.iconOnly).buttonStyle(.borderless).foregroundStyle(.secondary)
                    .opacity(isOver ? 1 : 0)
                    .help("Remove")
            }
        }
        .onHover { isOver = $0 }
        .contextMenu {
            if let open = item.open { Button("Open") { madi.press(open) } }

            if let remove = item.remove { Button("Remove", role: .destructive) { madi.press(remove) } }
        }
        .background {
            if item.selected == true {
                RoundedRectangle(cornerRadius: 6).fill(Color.accentColor.opacity(0.2)).padding(.horizontal, -6).padding(.vertical, -4)
            }
        }
    }

    private var line: some View {
        HStack(spacing: 10) {
            if let image = item.image, !image.isEmpty {
                PictureView(address: image).frame(width: 32, height: 32).clipShape(.rect(cornerRadius: 6)).accessibilityHidden(true)
            }

            Text(item.label ?? "")
                .strikethrough(item.done == true)
                .foregroundStyle(item.done == true ? Color.secondary : Color.primary)
            Spacer(minLength: 12)

            if let note = item.note, !note.isEmpty { Text(note).foregroundStyle(.secondary) }
        }
    }
}

// The calendar of the Mac can't mark days, so this one is drawn here. Which month is there isn't in the recording
struct CalendarView: View {
    let marked: Set<String>
    @Binding var day: String
    @State private var month: Date?

    private var calendar: Calendar {
        var ours = Day.calendar

        ours.locale = .current
        ours.firstWeekday = Calendar.current.firstWeekday
        return ours
    }

    // Noon of the first day of the month that's there
    private var first: Date {
        var parts = calendar.dateComponents([.year, .month], from: month ?? Day.date(of: day))

        parts.day = 1
        parts.hour = 12
        return calendar.date(from: parts) ?? .now
    }

    var body: some View {
        let calendar = calendar, first = first
        let count = calendar.range(of: .day, in: .month, for: first)?.count ?? 30
        let before = (calendar.component(.weekday, from: first) - calendar.firstWeekday + 7) % 7
        let names = calendar.veryShortStandaloneWeekdaySymbols

        VStack(spacing: 6) {
            HStack {
                Text(first.formatted(.dateTime.month(.wide).year())).fontWeight(.semibold)
                Spacer()
                turn("Previous month", "chevron.backward", -1)
                Button("Today") { month = nil; day = Day.text(of: .now) }
                turn("Next month", "chevron.forward", 1)
            }
            .buttonStyle(.borderless)

            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 0), count: 7), spacing: 2) {
                // Days have their numbers as ids, and one that's there already is left out
                ForEach(0..<7, id: \.self) { at in
                    Text(names[(at + calendar.firstWeekday - 1) % 7]).font(.caption).foregroundStyle(.secondary)
                        .id("name \(at)").accessibilityHidden(true)
                }

                ForEach(0..<before, id: \.self) { at in Color.clear.frame(height: 1).id("before \(at)").accessibilityHidden(true) }

                ForEach(1...count, id: \.self) { number in
                    DayView(date: calendar.date(byAdding: .day, value: number - 1, to: first) ?? first, marked: marked, day: $day)
                }
            }
        }
        .padding(.vertical, 4)
        // A step can choose another day, which should be there then
        .onChange(of: day) { month = nil }
    }

    private func turn(_ label: String, _ picture: String, _ by: Int) -> some View {
        Button(label, systemImage: picture) { month = calendar.date(byAdding: .month, value: by, to: first) }
            .labelStyle(.iconOnly).help(label)
    }
}

struct DayView: View {
    let date: Date, marked: Set<String>
    @Binding var day: String

    var body: some View {
        let text = Day.text(of: date), isChosen = text == day, isToday = text == Day.text(of: .now)

        Button { day = text } label: {
            VStack(spacing: 1) {
                Text(String(Day.calendar.component(.day, from: date)))
                    .monospacedDigit()
                    .fontWeight(isToday ? .bold : .regular)
                    .foregroundStyle(isChosen ? Color.white : isToday ? Color.accentColor : Color.primary)
                    .frame(width: 26, height: 26)
                    .background(isChosen ? Color.accentColor : Color.clear, in: .circle)
                Circle().fill(marked.contains(text) ? Color.accentColor : Color.clear).frame(width: 5, height: 5)
            }
            .frame(maxWidth: .infinity)
            .contentShape(.rect)
        }
        .buttonStyle(.plain)
        .accessibilityLabel(date.formatted(.dateTime.month(.wide).day()) + (marked.contains(text) ? ", marked" : ""))
        .accessibilityAddTraits(isChosen ? .isSelected : [])
    }
}
