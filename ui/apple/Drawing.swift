import CoreText
import SwiftUI

// Shapes that the program says, drawn as wide as there is space for. What can be pressed or moved is a view of its own
// in front of them, so that VoiceOver finds it, and a finger anywhere else still scrolls
struct DrawingView: View {
    @Environment(Madi.self) private var madi
    @Environment(\.colorScheme) private var scheme
    @GestureState private var moved: Moved?
    let drawing: Part

    // A shape that's being moved is only ahead of the program until it's let go. Another shape can have its number by
    // then, if a reply came in the meantime
    private struct Moved: Equatable {
        let id: String
        let by: CGSize
    }

    private var size: CGSize { CGSize(width: drawing.width ?? 1, height: drawing.height ?? 1) }
    private var grid: Double { drawing.grid ?? 1 }

    var body: some View {
        let holds = Hold.all(in: drawing), label = drawing.label ?? ""

        Color.clear
            .aspectRatio(size, contentMode: .fit)
            .overlay {
                GeometryReader { place in
                    let scale = place.size.width / size.width

                    ZStack(alignment: .topLeading) {
                        picture(holds, scale: scale)
                        ForEach(holds) { view(of: $0, scale: scale) }
                    }
                    .coordinateSpace(.named("drawing"))
                }
            }
            .clipped()
            .frame(maxWidth: .infinity, maxHeight: 560)
            .padding(.vertical, 4)
            .accessibilityElement(children: holds.isEmpty ? .ignore : .contain)
            .accessibilityLabel(label)
            .accessibilityAddTraits(holds.isEmpty ? .isImage : [])
    }

    @ViewBuilder
    private func picture(_ holds: [Hold], scale: Double) -> some View {
        let canvas = Canvas { context, _ in
            var number = 0

            context.scaleBy(x: scale, y: scale)
            draw(drawing.parts ?? [], in: context, holds: holds, number: &number)
        }
        .accessibilityHidden(true)

        if let press = drawing.press {
            canvas.contentShape(.rect).gesture(SpatialTapGesture().onEnded { tap in
                madi.press("\(press) \(tidy(within(tap.location.x / scale, size.width))) \(tidy(within(tap.location.y / scale, size.height)))")
            })
        } else {
            canvas
        }
    }

    // The numbers of the shapes that can be moved are counted like in Hold.all
    private func draw(_ parts: [Part], in context: GraphicsContext, holds: [Hold], number: inout Int) {
        // The one that's being moved is in front of the others
        let starts = parts.map { part in
            defer { number += part.heldCount }
            return number
        }
        let isMoved = { (at: Int) in moved != nil && parts[at].isHeld && holds.indices.contains(starts[at]) && holds[starts[at]].id == moved?.id }

        for at in parts.indices.filter({ !isMoved($0) }) + parts.indices.filter(isMoved) {
            let part = parts[at]
            var context = context, number = starts[at] + (part.isHeld ? 1 : 0)

            if let moved, isMoved(at) { context.translateBy(x: moved.by.width, y: moved.by.height) }

            if part.word == "group" {
                context.translateBy(x: part.x ?? 0, y: part.y ?? 0)
                draw(part.parts ?? [], in: context, holds: holds, number: &number)
            } else if part.word == "text" {
                let text = Text(part.words ?? "").font(.system(size: part.size ?? 16, weight: part.kind == "strong" ? .semibold : .regular))
                    .foregroundStyle(color(part.color ?? (part.kind == "note" ? "gray" : part.kind == "problem" ? "red" : "ink")))

                context.draw(text, at: part.place, anchor: part.align == "left" ? .leading : part.align == "right" ? .trailing : .center)
            } else {
                let thick = part.thick ?? 2, isLine = part.word == "line" || part.word == "path"

                // One with only an outline is empty
                if !isLine, part.color != nil || part.outline == nil {
                    context.fill(part.outlinePath, with: .color(color(part.color ?? "ink")))
                }

                if thick > 0, let line = isLine ? part.color ?? "ink" : part.outline {
                    context.stroke(part.outlinePath, with: .color(color(line)),
                                   style: StrokeStyle(lineWidth: thick, lineCap: isLine ? .round : .butt, lineJoin: .round))
                }
            }
        }
    }

    @ViewBuilder
    private func view(of hold: Hold, scale: Double) -> some View {
        // A finger is less exact than a pointer, so small shapes are a bit bigger for it
        let bounds = hold.path.boundingRect, least = min(bounds.width, bounds.height) * scale
        let more = min(max((44 - least) / 2, 0), 14) / scale
        let frame = bounds.insetBy(dx: -more, dy: -more)
        let base = Color.clear
            .contentShape(hold.touched(more: more, in: frame, scale: scale))
            .frame(width: frame.width * scale, height: frame.height * scale)
            .accessibilityElement()
            .accessibilityLabel(hold.name)
            .accessibilityAddTraits(.isButton)

        Group {
            if let drag = hold.part.drag {
                base.highPriorityGesture(moving(hold, drag, scale: scale))
                    .accessibilityActions {
                        Button("Move left") { nudge(hold, drag, -1, 0) }
                        Button("Move right") { nudge(hold, drag, 1, 0) }
                        Button("Move up") { nudge(hold, drag, 0, -1) }
                        Button("Move down") { nudge(hold, drag, 0, 1) }
                    }
            } else {
                base.onTapGesture { madi.press(hold.part.press) }
            }
        }
        .accessibilityAction { madi.press(hold.part.press) }
        .offset(x: frame.minX * scale, y: frame.minY * scale)
    }

    private func moving(_ hold: Hold, _ drag: String, scale: Double) -> some Gesture {
        DragGesture(minimumDistance: 0, coordinateSpace: .named("drawing"))
            .updating($moved) { now, moved, _ in
                if moved != nil || isFar(now) { moved = Moved(id: hold.id, by: by(now, scale: scale)) }
            }
            .onEnded { now in
                let by = by(now, scale: scale)

                if !isFar(now) {
                    madi.press(hold.part.press)
                } else if by != .zero {
                    drop(hold, drag, by)
                }
            }
    }

    private func isFar(_ now: DragGesture.Value) -> Bool { hypot(now.translation.width, now.translation.height) >= 4 }

    // It stays below the finger, which can't take it out of the drawing
    private func by(_ now: DragGesture.Value, scale: Double) -> CGSize {
        CGSize(
            width: near(within(now.location.x / scale, size.width) - now.startLocation.x / scale),
            height: near(within(now.location.y / scale, size.height) - now.startLocation.y / scale))
    }

    private func nudge(_ hold: Hold, _ drag: String, _ x: Double, _ y: Double) {
        let one = max(grid, near(size.width / 20)), bounds = hold.path.boundingRect

        if CGRect(origin: .zero, size: size).contains(CGPoint(x: bounds.midX + x * one, y: bounds.midY + y * one)) {
            drop(hold, drag, CGSize(width: x * one, height: y * one))
        }
    }

    // Only where it ends gets to the program, and into the recording
    private func drop(_ hold: Hold, _ drag: String, _ by: CGSize) {
        let from = hold.part.place

        madi.press("\(drag) \(tidy(from.x + by.width)) \(tidy(from.y + by.height))")
    }

    private func near(_ by: Double) -> Double { (by / grid).rounded() * grid }
    private func within(_ value: Double, _ most: Double) -> Double { min(max(value, 0), most) }
    private func tidy(_ number: Double) -> String { String(format: "%.6f", locale: Locale(identifier: "en_US_POSIX"), number) }

    // The ones with a name are the colors of Apple, which are different in dark mode
    private func color(_ name: String) -> Color {
        switch name {
        case "paper": return scheme == .dark ? Color(white: 0.11) : .white
        case "gray": return .gray
        case "accent": return .accentColor
        case "red": return .red
        case "orange": return .orange
        case "yellow": return .yellow
        case "green": return .green
        case "teal": return .teal
        case "blue": return .blue
        case "purple": return .purple
        case "pink": return .pink
        case "brown": return .brown
        default:
            guard name.hasPrefix("#"), let number = Int(name.dropFirst(), radix: 16) else { return .primary }

            return Color(red: Double(number >> 16) / 255, green: Double(number >> 8 & 255) / 255, blue: Double(number & 255) / 255)
        }
    }
}

// A shape that can be pressed or moved, and where it is in the drawing. One inside of another comes later, so it's in front
struct Hold: Identifiable {
    let id, name: String
    let part: Part
    let path: Path

    static func all(in drawing: Part) -> [Hold] {
        var holds: [Hold] = []

        func look(_ parts: [Part], _ x: Double, _ y: Double) {
            for part in parts {
                if part.isHeld {
                    let name = part.label ?? part.allWords

                    holds.append(Hold(id: "\(holds.count) \(name)", name: name, part: part, path: part.outlinePath.offsetBy(dx: x, dy: y)))
                }

                if part.word == "group" { look(part.parts ?? [], x + (part.x ?? 0), y + (part.y ?? 0)) }
            }
        }

        look(drawing.parts ?? [], 0, 0)
        return holds
    }

    // A line has nothing inside, so it's what is next to it
    func touched(more: Double, in frame: CGRect, scale: Double) -> Path {
        let isLine = part.word == "line" || part.word == "path"
        let edge = path.strokedPath(StrokeStyle(lineWidth: max(more * 2, part.thick ?? 2), lineCap: .round, lineJoin: .round))
        var all = isLine ? Path() : path

        all.addPath(edge)
        return all.applying(CGAffineTransform(scaleX: scale, y: scale).translatedBy(x: -frame.minX, y: -frame.minY))
    }
}

extension Part {
    var isHeld: Bool { word != "drawing" && (press != nil || drag != nil) }
    var heldCount: Int { (isHeld ? 1 : 0) + (word == "group" ? (parts ?? []).map(\.heldCount).reduce(0, +) : 0) }
    var allWords: String { ([words ?? ""] + (parts ?? []).map(\.allWords)).filter { !$0.isEmpty }.joined(separator: " ") }

    // A path and a polygon are where their first point is
    var place: CGPoint { points?.first.map { CGPoint(x: $0[0], y: $0[1]) } ?? CGPoint(x: x ?? 0, y: y ?? 0) }

    // Where its edge is. That of a text is the box around it
    var outlinePath: Path {
        switch word {
        case "line":
            return Path { $0.move(to: place); $0.addLine(to: CGPoint(x: to_x ?? 0, y: to_y ?? 0)) }
        case "path", "polygon":
            return Path {
                $0.addLines((points ?? []).map { CGPoint(x: $0[0], y: $0[1]) })
                if word == "polygon" { $0.closeSubpath() }
            }
        case "circle":
            let radius = radius ?? 0

            return Path(ellipseIn: CGRect(x: place.x - radius, y: place.y - radius, width: radius * 2, height: radius * 2))
        case "rectangle":
            let size = CGSize(width: width ?? 0, height: height ?? 0), corner = Swift.min(corner ?? 0, Swift.min(size.width, size.height) / 2)

            return Path(roundedRect: CGRect(origin: place, size: size), cornerRadius: corner, style: .circular)
        case "group":
            return Path { path in (parts ?? []).forEach { path.addPath($0.outlinePath.offsetBy(dx: x ?? 0, dy: y ?? 0)) } }
        case "text":
            let high = size ?? 16
            let font = CTFontCreateUIFontForLanguage(.system, high, nil) as Any
            let line = CTLineCreateWithAttributedString(
                NSAttributedString(string: words ?? "", attributes: [NSAttributedString.Key(kCTFontAttributeName as String): font]))
            let wide = CTLineGetTypographicBounds(line, nil, nil, nil)
            let left = align == "left" ? 0 : align == "right" ? wide : wide / 2

            return Path(CGRect(x: place.x - left, y: place.y - high * 0.6, width: wide, height: high * 1.2))
        default:
            return Path()
        }
    }
}
