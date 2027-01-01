import AppKit

// Goes through the app like someone would, with the keyboard, the menus and the pointer. test.sh then takes the
// recording, and compares it with the other devices. The recipes are from tests/ui/recipes.madi
@main
enum Meals {
    static func main() {
        let words = CommandLine.arguments

        guard words.count == 4, let pid = pid_t(words[2]) else {
            print("Usage: tapping what pid folder")
            exit(1)
        }

        guard AXIsProcessTrusted() else {
            print("The terminal needs the permission for Accessibility, in System Settings > Privacy & Security")
            exit(1)
        }

        let app = Tapping(pid: pid, out: words[3])

        switch words[1] {
        case "offline": offline(app)
        case "meals": meals(app)
        case "changed": changed(app)
        default: elsewhere(app)
        }
    }

    // Without a network it says so, and can try again, also after the window was closed
    static func offline(_ app: Tapping) {
        app.see("Try again")
        app.shoot("0-offline")
        app.key(Key.w, .maskCommand)
    }

    static func meals(_ app: Tapping) {
        app.press("Try again")

        // Getting to the end of the list brings more
        app.see("Smoky beef stew")
        app.shoot("1-recipes")
        app.scroll(to: "Smoky dessert stew")

        app.click(app.see("Quick beef soup", [kAXButtonRole]))
        app.see("Olive oil")
        app.shoot("2-recipe")
        app.press("Plan it")
        app.setHour(in: "Time")
        app.shoot("3-sheet")
        app.key(Key.enter)
        app.missing("Cancel")
        app.see("Planned for")
        app.press("Add to shopping list")
        app.see("5 things added to your list")
        app.shoot("4-message")
        app.press("Show")

        app.press("2 Onions")
        app.remove("3 cloves Garlic")
        app.press("Undo")
        app.see("3 cloves Garlic", [kAXCheckBoxRole])
        app.remove("3 cloves Garlic")
        app.see("1 of 4")

        for what in ["Soap", "soap"] {
            app.key(Key.n, .maskCommand)
            app.write(what, in: "What")
            app.key(Key.enter)

            if what == "Soap" { app.missing("Cancel") }
        }

        // The rule of the program refuses this
        app.see("That is on the list already")
        app.shoot("5-refused")
        app.press("OK")
        app.key(Key.escape)
        app.missing("Cancel")
        app.press("Hide what I have")
        app.missing("2 Onions")
        app.shoot("6-shopping")

        app.click(app.see("Plan", [kAXStaticTextRole]))
        app.see("At 19:30")
        app.shoot("7-plan")

        // A guest sits down, and is moved to the other side of the table
        app.reveal(app.see("Seat 5", [kAXButtonRole]))
        app.click(app.see("Seat 2", [kAXButtonRole]))
        app.write("Ana", in: "Name")
        app.key(Key.enter)
        app.missing("Cancel")
        app.move(app.see("Ana", [kAXButtonRole]), to: app.see("Seat 5", [kAXButtonRole]))
        app.see("Seat 2", [kAXButtonRole])
        app.missing("Seat 5")
        app.shoot("7-table")

        // Another day of this month, and today again
        let calendar = Calendar(identifier: .gregorian), today = calendar.component(.day, from: .now)
        let month = Date.now.formatted(.dateTime.month(.wide))

        app.scroll(to: "\(month) \(today), marked", up: true)
        app.press("\(month) \(today > 1 ? today - 1 : today + 1)")
        app.see("Nothing planned. Open a recipe to plan it")
        app.press("\(month) \(today), marked")
        app.press("Quick beef soup", [kAXCheckBoxRole])
        app.drag(app.see("Stars", [kAXSliderRole]))
        app.shoot("8-stars")
        app.press("Had it")
        app.see("★★★★★")

        app.key(Key.four, .maskCommand)
        app.see("Goal for a week", [kAXIncrementorRole]).act(kAXIncrementAction)
        app.see("1 of 5")
        app.shoot("9-cooked")

        // A recipe of one's own, which asks before it's removed
        app.key(Key.one, .maskCommand)
        app.key(Key.n, .maskCommand)
        app.write("Toast", in: "Name")
        app.write("Bread, butter", in: "What it needs, with commas")
        app.press("Add recipe")
        app.missing("Cancel")
        app.see("Toast is with your own recipes")
        app.choose("My own", in: "Kind")
        app.missing("Smoky beef stew")
        app.press("Toast")
        app.press("Remove recipe")
        app.see("This also takes it out of your plan.")
        app.shoot("10-asks")
        app.press("Cancel")
        app.missing("This also takes it out of your plan.")
        app.press("Remove recipe")
        app.see("This also takes it out of your plan.")
        app.pressInAlert("Remove recipe")
        app.see("Nothing here yet")

        // Going back with the keyboard is a step like any other
        app.choose("All", in: "Kind")
        app.write("golden seafood", in: "Search")
        app.press("Search the web for 'golden seafood'")
        app.press("Golden seafood skewers")
        app.see("Cook it slowly.")
        app.key(Key.left, .maskCommand)
        app.missing("Cook it slowly.")
        app.press("Golden seafood skewers")
        app.see("Cook it slowly.")
        app.shoot("11-search")
        app.key(Key.w, .maskCommand)
    }

    // test.sh changes the program while the window is open
    static func changed(_ app: Tapping) {
        app.see("Dishes")
        app.see("Cook it slowly.")
    }

    // Starts with whatever recording test.sh put there. Nothing is asked again, so it works without a network
    static func elsewhere(_ app: Tapping) {
        app.see("Cook it slowly.")
        app.shoot("12-from-elsewhere")
        app.key(Key.four, .maskCommand)
        app.see("★★★★★")
        app.key(Key.three, .maskCommand)
        app.see("Soap")
        app.missing("2 Onions")
        app.key(Key.w, .maskCommand)
    }
}
