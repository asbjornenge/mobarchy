import QtCore
import QtQml

// The assistant, as the owner wants it (ADR 0060), in ~/.config/mobarchy/assistant.ini,
// [assistant]: what the agent reads too (mobarchy_agent.assistant). One of these: Assistant.
Settings {
    location: StandardPaths.writableLocation(StandardPaths.GenericConfigLocation) + "/mobarchy/assistant.ini"
    category: "assistant"
    // what it is called, and calls itself
    property string name: "Frigg"
    // its voice: "phone" (the phone's own speech, no account) | "elevenlabs" (a live agent)
    property string voice: "phone"
    // the language spoken with it: "auto" (the system's) or a code (no, en, ...)
    property string language: "auto"
    // its wake phrase ("Hei <name>") starts a conversation: "always" | "charging" | "off"
    property string wake: "off"
    // the phrase that wakes it (a model for it is needed: hei_<name>.onnx). (A function: a
    // property here would be written to the file too.)
    function wakePhrase(): string {
        return (["no", "nb", "nn", "da", "sv"].includes(
            language === "auto" ? Qt.locale().name.split("_")[0] : language) ? "Hei " : "Hey ") + name
    }
    // (taken over from frigg.ini, Frigg's settings before ADR 0060)
    property bool migrated: false
}
