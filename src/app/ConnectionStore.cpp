#include "ConnectionStore.h"

#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/xml/xml.h>

#include <algorithm>

// File format (version 1):
//
// <?xml version="1.0" encoding="UTF-8"?>
// <VoyagerEditor version="1">
//   <MidiConnection saved="2026-11-09T10:00:00">
//     <Input>UM-ONE 0</Input>
//     <Output>UM-ONE 1</Output>
//     <Channel>1</Channel>                 <!-- 1-16 -->
//     <DeviceId>0</DeviceId>               <!-- SysEx device ID 0-127 -->
//   </MidiConnection>
//   <Announcements debounceSeconds="0.05"/>  <!-- optional; 0 to 5 seconds -->
//   <ConnectionCheck heartbeatSeconds="30"/> <!-- optional; 0 (off) to 3600 seconds -->
// </VoyagerEditor>

namespace {

constexpr int kVersion = 1;
const char* kRoot = "VoyagerEditor";

wxXmlNode* findChild(const wxXmlNode* parent, const wxString& name) {
    for (wxXmlNode* n = parent ? parent->GetChildren() : nullptr; n; n = n->GetNext())
        if (n->GetType() == wxXML_ELEMENT_NODE && n->GetName() == name) return n;
    return nullptr;
}

wxString childText(const wxXmlNode* parent, const wxString& name) {
    wxXmlNode* n = findChild(parent, name);
    return n ? n->GetNodeContent().Trim().Trim(false) : wxString();
}

long childLong(const wxXmlNode* parent, const wxString& name, long fallback) {
    long v = fallback;
    if (!childText(parent, name).ToLong(&v)) return fallback;
    return v;
}

wxXmlNode* addTextChild(wxXmlNode* parent, const wxString& name, const wxString& text) {
    auto* n = new wxXmlNode(wxXML_ELEMENT_NODE, name);
    n->AddChild(new wxXmlNode(wxXML_TEXT_NODE, wxString(), text));
    parent->AddChild(n);  // appends: children stay in document order
    return n;
}

}  // namespace

wxString ConnectionStore::filePath() {
    wxFileName fn(wxStandardPaths::Get().GetUserDataDir(), "settings.xml");
    return fn.GetFullPath();
}

bool ConnectionStore::load(SavedConnection& out, wxString& error) {
    error.clear();
    const wxString path = filePath();
    if (!wxFileName::FileExists(path)) return false;

    wxLogNull quiet;  // report problems through 'error', not message boxes
    wxXmlDocument doc;
    if (!doc.Load(path)) {
        error = "Could not read " + path + " (not valid XML).";
        return false;
    }
    wxXmlNode* root = doc.GetRoot();
    if (!root || root->GetName() != kRoot) {
        error = path + " is not a Voyager Editor settings file.";
        return false;
    }
    long version = 0;
    root->GetAttribute("version", "0").ToLong(&version);
    if (version > kVersion) {
        error = path + " was written by a newer version of the editor.";
        return false;
    }
    wxXmlNode* conn = findChild(root, "MidiConnection");
    if (!conn) {
        error = path + " has no MidiConnection entry.";
        return false;
    }

    SavedConnection c;
    c.inputPort = childText(conn, "Input");
    c.outputPort = childText(conn, "Output");
    c.channel = std::clamp(static_cast<int>(childLong(conn, "Channel", 1)) - 1, 0, 15);
    c.deviceId = std::clamp(static_cast<int>(childLong(conn, "DeviceId", 0)), 0, 127);
    c.savedAt.ParseISOCombined(conn->GetAttribute("saved"));
    if (c.inputPort.empty() || c.outputPort.empty()) {
        error = path + " does not name both a MIDI input and output.";
        return false;
    }
    out = c;
    return true;
}

bool ConnectionStore::loadOptions(AppOptions& out) {
    const wxString path = filePath();
    if (!wxFileName::FileExists(path)) return false;
    wxLogNull quiet;
    wxXmlDocument doc;
    if (!doc.Load(path) || !doc.GetRoot() || doc.GetRoot()->GetName() != kRoot) return false;
    wxXmlNode* a = findChild(doc.GetRoot(), "Announcements");
    wxXmlNode* c = findChild(doc.GetRoot(), "ConnectionCheck");
    double v = 0;
    if (a && a->GetAttribute("debounceSeconds").Trim().Trim(false).ToCDouble(&v) && v >= 0 &&
        v <= AppOptions::kMaxDebounceSeconds)
        out.announceDebounceSeconds = v;
    long s = 0;
    if (c && c->GetAttribute("heartbeatSeconds").Trim().Trim(false).ToLong(&s) && s >= 0 &&
        s <= AppOptions::kMaxHeartbeatSeconds)
        out.heartbeatSeconds = static_cast<int>(s);
    return a && c;
}

bool ConnectionStore::save(const SavedConnection& in, const AppOptions& options, wxString& error) {
    error.clear();
    const wxString path = filePath();
    wxFileName fn(path);
    if (!fn.DirExists() && !fn.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        error = "Could not create the folder " + fn.GetPath();
        return false;
    }

    auto* root = new wxXmlNode(wxXML_ELEMENT_NODE, kRoot);
    root->AddAttribute("version", wxString::Format("%d", kVersion));
    wxXmlDocument doc;
    doc.SetRoot(root);

    auto* conn = new wxXmlNode(wxXML_ELEMENT_NODE, "MidiConnection");
    conn->AddAttribute("saved", (in.savedAt.IsValid() ? in.savedAt : wxDateTime::Now()).FormatISOCombined());
    root->AddChild(conn);
    addTextChild(conn, "Input", in.inputPort);
    addTextChild(conn, "Output", in.outputPort);
    addTextChild(conn, "Channel", wxString::Format("%d", in.channel + 1));
    addTextChild(conn, "DeviceId", wxString::Format("%d", in.deviceId));

    root->AddChild(new wxXmlNode(wxXML_COMMENT_NODE, wxString(),
                                 " Seconds to wait after the last CC / program change / SysEx message from the "
                                 "synth before announcing the change (0 to 5). "));
    auto* ann = new wxXmlNode(wxXML_ELEMENT_NODE, "Announcements");
    ann->AddAttribute("debounceSeconds", wxString::FromCDouble(options.announceDebounceSeconds));
    root->AddChild(ann);
    root->AddChild(new wxXmlNode(wxXML_COMMENT_NODE, wxString(),
                                 " Seconds between connection checks while connected (0 = none, up to 3600). "
                                 "Each check asks the Voyager for its panel. "));
    auto* chk = new wxXmlNode(wxXML_ELEMENT_NODE, "ConnectionCheck");
    chk->AddAttribute("heartbeatSeconds", wxString::Format("%d", options.heartbeatSeconds));
    root->AddChild(chk);

    // Write to a temporary file and rename, so an interrupted save cannot corrupt the file.
    wxLogNull quiet;
    const wxString tmp = path + ".tmp";
    if (!doc.Save(tmp, 2)) {
        error = "Could not write " + tmp;
        return false;
    }
    if (!wxRenameFile(tmp, path, true)) {
        wxRemoveFile(tmp);
        error = "Could not replace " + path;
        return false;
    }
    return true;
}
