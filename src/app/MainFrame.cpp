#include "MainFrame.h"

#include <wx/aboutdlg.h>
#include <wx/config.h>
#include <wx/datetime.h>
#include <wx/filedlg.h>
#include <wx/filename.h>

#include <algorithm>

#include "Accessibility.h"
#include "ContextHelp.h"
#include "EditorPanel.h"
#include "LibrarianPanel.h"

namespace {
enum {
    ID_MidiSettings = wxID_HIGHEST + 1,
    ID_CheckConnection,
    ID_GetPanel,
    ID_SendPanel,
    ID_ImportBank,
    ID_MergeLibrary,
    ID_ExportBank,
    ID_ImportPreset,
    ID_ExportPreset,
    ID_ShowLog,
    ID_ClearLog,
    ID_CancelTransfers,
    ID_ShowEditor,
    ID_ShowLibrarian,
    ID_ContextHelp,
    ID_Shortcuts,
    ID_ShowPage1,  // ID_ShowPage1 + 0..7
    ID_ShowPage8 = ID_ShowPage1 + 7,
    ID_Undo,
    ID_Redo,
    ID_Compare,
    ID_FindSetting,
    ID_CopyGroup,
    ID_Randomise,
};
wxString U8(const std::string& s) { return wxString::FromUTF8(s); }
const char* kSyxWildcard = "SysEx files (*.syx)|*.syx|All files (*.*)|*.*";
const char* kTitle = "Voyager Editor";
// A panel dump arriving this long after a connection check is taken as its (late) reply.
constexpr int64_t kLateReplyMs = 5000;
}  // namespace

MainFrame::MainFrame()
    : wxFrame(nullptr, wxID_ANY, kTitle, wxDefaultPosition, wxSize(1200, 820)), timer_(this) {
    SetSize(FromDIP(wxSize(1200, 820)));
    ctx_.log = [this](const wxString& s) { appendLog(s); };
    ctx_.status = [this](const wxString& message, bool problem) { announceStatus(message, problem); };
    ctx_.announceChange = [this](const wxString& key, const wxString& text) { announcer_.post(key, text); };

    splitter_ = new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_LIVE_UPDATE | wxSP_3DSASH);
    splitter_->SetMinimumPaneSize(FromDIP(60));
    splitter_->SetSashGravity(1.0);

    book_ = new AccessibleNotebook(splitter_);
    a11y::setName(book_, "Main");
    editor_ = new EditorPanel(book_, ctx_);
    librarian_ = new LibrarianPanel(book_, ctx_, *editor_);
    editor_->setLibrary(&librarian_->library());
    book_->AddPage(editor_, "Editor", true);
    book_->AddPage(librarian_, "Librarian");
    book_->setInitialFocus(librarian_, librarian_->listControl());

    log_ = new wxTextCtrl(splitter_, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                          wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP | wxTE_RICH2);
    log_->SetFont(wxFontInfo(9).Family(wxFONTFAMILY_TELETYPE));
    a11y::setName(log_, "MIDI log");
    splitter_->SplitHorizontally(book_, log_, -FromDIP(130));
    help::set(book_, "Main tabs",
              "The program's two tabs: Editor edits one Voyager sound, and Librarian keeps a library of presets and "
              "transfers them to and from the Voyager. Use Left and Right to choose a tab, or Ctrl+E and Ctrl+L from "
              "anywhere.");
    help::set(log_, "MIDI log",
              "The messages sent and received and other events, newest last. View > MIDI Log hides it and View > "
              "Clear Log empties it.");

    CreateStatusBar(3);
    int widths[] = {-2, -2, -1};
    SetStatusWidths(3, widths);
    buildMenu();

    ctx_.midi.setReceiveCallback([this](vy::Bytes b) {
        // RtMidi thread -> GUI thread.
        CallAfter([this, msg = std::move(b)]() mutable { onMidiIn(std::move(msg)); });
    });
    // A bank dump arrives in pieces, slowly: each piece restarts the transfer's timeout.
    ctx_.midi.setProgressCallback([this] {
        CallAfter([this] {
            if (closing_) return;
            const int64_t now = AppContext::now();
            ctx_.queue.keepAlive(now);
            conn_.onTraffic(now);  // the synth is busy sending, not gone
        });
    });

    loadSettings();
    if (firstRun_)
        startFirstRunSearch();
    else
        applyMidiSettings(false);
    Bind(wxEVT_TIMER, &MainFrame::onTimer, this, timer_.GetId());
    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::onClose, this);
    timer_.Start(20);
    updateStatus();
    appendLog("Voyager Editor ready. Configure ports with MIDI > Settings.");
}

MainFrame::~MainFrame() {
    timer_.Stop();
    ctx_.midi.setReceiveCallback(nullptr);
    ctx_.midi.setProgressCallback(nullptr);
    ctx_.midi.closeInput();
    ctx_.midi.closeOutput();
}

void MainFrame::buildMenu() {
    auto* file = new wxMenu;
    file->Append(wxID_NEW, "&New Library\tCtrl+N");
    file->Append(wxID_OPEN, "&Open Library...\tCtrl+O");
    file->Append(wxID_SAVE, "&Save Library\tCtrl+S");
    file->Append(wxID_SAVEAS, "Save Library &As...\tCtrl+Shift+S");
    file->AppendSeparator();
    file->Append(ID_MergeLibrary, "&Merge Library...", "Add the presets of a library file to this one, without replacing any");
    file->Append(ID_ImportBank, "Import into &Bank...", "Add the presets of a .syx file to the bank shown in the librarian");
    file->Append(ID_ExportBank, "E&xport Bank...", "Save the shown bank as a .syx file for other SysEx tools");
    file->AppendSeparator();
    file->Append(ID_ImportPreset, "&Import Preset into Editor...\tCtrl+I");
    file->Append(ID_ExportPreset, "&Export Editor Preset...\tCtrl+Shift+E");
    file->AppendSeparator();
    file->Append(wxID_EXIT, "E&xit");

    // Undo, redo and compare act on the editor's sound (on the Editor tab only).
    auto* edit = new wxMenu;
    edit->Append(ID_Undo, "&Undo\tCtrl+Z");
    edit->Append(ID_Redo, "&Redo\tCtrl+Y");
    edit->AppendSeparator();
    edit->AppendCheckItem(ID_Compare, "&Compare with Original\tF6");
    edit->AppendSeparator();
    edit->Append(ID_CopyGroup, "Copy &Pot Map or Axis...\tCtrl+Shift+P");
    edit->Append(ID_Randomise, "Rando&mise...\tCtrl+R");
    edit->AppendSeparator();
    edit->Append(ID_FindSetting, "&Find Setting...\tCtrl+F");

    auto* midi = new wxMenu;
    midi->Append(ID_MidiSettings, "&Settings...\tCtrl+M");
    midi->Append(ID_CheckConnection, "Check &Connection\tCtrl+K");
    midi->AppendSeparator();
    midi->Append(ID_GetPanel, "&Get Panel\tCtrl+G");
    midi->Append(ID_SendPanel, "Se&nd Panel\tCtrl+T");
    midi->AppendSeparator();
    midi->Append(ID_CancelTransfers, "&Cancel Transfers\tEsc");

    auto* view = new wxMenu;
    view->Append(ID_ShowEditor, "&Editor\tCtrl+E");
    view->Append(ID_ShowLibrarian, "Li&brarian\tCtrl+L");
    view->AppendSeparator();
    {
        const auto& pages = vy::ParamTable::instance().pages();
        for (int i = 0; i < 8; ++i) {
            wxString name = i < static_cast<int>(pages.size()) ? U8(pages[static_cast<size_t>(i)]) : wxString("All parameters");
            view->Append(ID_ShowPage1 + i, wxString::Format("%s\tCtrl+%d", name, i + 1));
        }
    }
    view->AppendSeparator();
    view->AppendCheckItem(ID_ShowLog, "MIDI &Log")->Check(true);
    view->Append(ID_ClearLog, "&Clear Log");

    auto* help = new wxMenu;
    help->Append(ID_ContextHelp, "&Help for the Current Item\tF1");
    help->Append(ID_Shortcuts, "&Keyboard Shortcuts\tShift+F1");
    help->Append(wxID_ABOUT, "&About");

    auto* bar = new wxMenuBar;
    bar->Append(file, "&File");
    bar->Append(edit, "&Edit");
    bar->Append(midi, "&MIDI");
    bar->Append(view, "&View");
    bar->Append(help, "&Help");
    SetMenuBar(bar);

    Bind(wxEVT_MENU, [this](wxCommandEvent&) { fileNew(); }, wxID_NEW);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { fileOpen(); }, wxID_OPEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { fileSave(false); }, wxID_SAVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { fileSave(true); }, wxID_SAVEAS);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { importIntoBank(); }, ID_ImportBank);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { mergeLibrary(); }, ID_MergeLibrary);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { exportBank(); }, ID_ExportBank);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { importPreset(); }, ID_ImportPreset);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { exportPreset(); }, ID_ExportPreset);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { showMidiSettings(); }, ID_MidiSettings);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { checkConnectionNow(); }, ID_CheckConnection);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { editor_->requestPanel(); }, ID_GetPanel);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { editor_->sendPanel(); }, ID_SendPanel);
    // On the Editor tab only, so Ctrl+Z elsewhere does not change the editor's sound unseen.
    auto onEditor = [this] {
        if (book_->GetCurrentPage() == editor_) return true;
        a11y::announce(this, "Undo, redo, compare, copy pot map and randomise work on the Editor tab. Press Ctrl+E to go there.");
        return false;
    };
    Bind(wxEVT_MENU, [this, onEditor](wxCommandEvent&) { if (onEditor()) editor_->undo(); }, ID_Undo);
    Bind(wxEVT_MENU, [this, onEditor](wxCommandEvent&) { if (onEditor()) editor_->redo(); }, ID_Redo);
    Bind(wxEVT_MENU, [this, onEditor](wxCommandEvent&) { if (onEditor()) editor_->toggleCompare(); }, ID_Compare);
    Bind(wxEVT_MENU, [this, onEditor](wxCommandEvent&) { if (onEditor()) editor_->copyGroupDialog(); }, ID_CopyGroup);
    Bind(wxEVT_MENU, [this, onEditor](wxCommandEvent&) { if (onEditor()) editor_->randomiseDialog(); }, ID_Randomise);
    // Ctrl+F: the Find box on the Librarian tab, Find Setting on the Editor tab. The menu says which.
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (book_->GetCurrentPage() == librarian_) librarian_->focusSearch();
        else editor_->findSettingDialog();
    }, ID_FindSetting);
    Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) {
        e.SetText(book_->GetCurrentPage() == librarian_ ? "&Find Preset\tCtrl+F" : "&Find Setting...\tCtrl+F");
    }, ID_FindSetting);
    // The menu says what would be undone or redone ("Undo Filter, Cutoff").
    auto menuText = [](wxString label, const char* keys) {
        label.Replace("&", "&&");
        return "&" + label + "\t" + keys;
    };
    Bind(wxEVT_UPDATE_UI, [this, menuText](wxUpdateUIEvent& e) { e.SetText(menuText(editor_->undoLabel(), "Ctrl+Z")); },
         ID_Undo);
    Bind(wxEVT_UPDATE_UI, [this, menuText](wxUpdateUIEvent& e) { e.SetText(menuText(editor_->redoLabel(), "Ctrl+Y")); },
         ID_Redo);
    Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) { e.Check(editor_->comparing()); }, ID_Compare);
    // Page shortcuts say the page's name, then move focus into the page.
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { book_->showPage(0); }, ID_ShowEditor);
    Bind(wxEVT_MENU, [this](wxCommandEvent& e) { editor_->showPage(e.GetId() - ID_ShowPage1); }, ID_ShowPage1,
         ID_ShowPage8);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { book_->showPage(1); }, ID_ShowLibrarian);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (librarian_->cancelTransfers()) return;  // says how many were done
        if (!ctx_.queue.busy()) return;
        ctx_.queue.cancelAll();
        announceStatus("Transfers cancelled.", false);
    }, ID_CancelTransfers);
    Bind(wxEVT_MENU, [this](wxCommandEvent& e) {
        if (e.IsChecked() && !splitter_->IsSplit())
            splitter_->SplitHorizontally(book_, log_, -FromDIP(130));
        else if (!e.IsChecked() && splitter_->IsSplit())
            splitter_->Unsplit(log_);
    }, ID_ShowLog);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { log_->Clear(); }, ID_ClearLog);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { showShortcuts(); }, ID_Shortcuts);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxWindow* focus = wxWindow::FindFocus();
        help::show(focus ? focus : this, this, [this] { showShortcuts(); });
    }, ID_ContextHelp);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxAboutDialogInfo info;
        info.SetName(kTitle);
        info.SetVersion("0.1");
        info.SetDescription("Editor and librarian for the Moog Minimoog Voyager.\n"
                            "Built with wxWidgets and RtMidi.\n"
                            "Based on the Voyager User's Manual and the Voyager SysEx dump format.");
        wxAboutBox(info, this);
    }, wxID_ABOUT);
}

void MainFrame::showShortcuts() {
    static const char* text =
        "Anywhere in the program\r\n"
        "  F1: help for the item with focus; Shift+F1: this list\r\n"
        "  Ctrl+E, Ctrl+L: Editor and Librarian tabs\r\n"
        "  Ctrl+1 to Ctrl+8: editor sections\r\n"
        "  Ctrl+Tab, Ctrl+Shift+Tab (or Ctrl+Page Down, Ctrl+Page Up): next and previous tab\r\n"
        "  Ctrl+Z, Ctrl+Y: undo and redo changes to the editor's sound (on the Editor tab)\r\n"
        "  F6: compare the edited sound with the original, and back (on the Editor tab)\r\n"
        "  Ctrl+Shift+P: copy a pot map or touch surface axis, also from a library preset (on the Editor tab)\r\n"
        "  Ctrl+R: randomise settings (on the Editor tab)\r\n"
        "  Ctrl+F: find a setting and go to it (Editor tab); find presets (Librarian tab)\r\n"
        "  Ctrl+G: get the Voyager's panel; Ctrl+T: send the panel\r\n"
        "  Ctrl+M: MIDI settings; Ctrl+K: check the connection\r\n"
        "  Esc: cancel transfers\r\n"
        "  Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S: new, open, save, save library as\r\n"
        "  Ctrl+I, Ctrl+Shift+E: import a preset into the editor, export the editor's preset\r\n"
        "\r\n"
        "Editor tab\r\n"
        "  Alt+N: preset name; Alt+G, Alt+S: get and send the panel; Alt+I: Init\r\n"
        "  Alt+L: Live; Alt+O: Follow preset changes\r\n"
        "\r\n"
        "Librarian tab\r\n"
        "  Alt+O: Show; Alt+D: Find; Alt+Y: Sort by; Alt+L: Favourites only\r\n"
        "  Alt+B: select the bank before transfers; Alt+R: verify writes\r\n"
        "\r\n"
        "Librarian Find box\r\n"
        "  Enter or Down: move to the presets found\r\n"
        "\r\n"
        "Librarian list\r\n"
        "  Enter: edit the selected preset\r\n"
        "  Ctrl+C, Ctrl+V: copy and paste; Delete: clear; F2: rename; Ctrl+D: favourite, on or off\r\n"
        "\r\n"
        "Number boxes\r\n"
        "  Type a value and press Enter or Tab, or Up and Down: change by 1; Page Up / Page Down: larger steps\r\n"
        "  Ctrl+Home / Ctrl+End: minimum and maximum; Ctrl+Delete: reset to the default\r\n";
    wxDialog dlg(this, wxID_ANY, "Keyboard Shortcuts", wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    auto* t = new wxTextCtrl(&dlg, wxID_ANY, text, wxDefaultPosition, dlg.FromDIP(wxSize(640, 420)),
                             wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    a11y::setName(t, "Keyboard shortcuts");
    help::set(t, "Keyboard shortcuts",
              "Every keyboard shortcut in the program, grouped by where it works. Use the arrow keys to read the list, "
              "and Escape to close it.");
    help::enableF1(&dlg);
    auto* s = new wxBoxSizer(wxVERTICAL);
    s->Add(t, 1, wxEXPAND | wxALL, dlg.FromDIP(8));
    s->Add(dlg.CreateStdDialogButtonSizer(wxOK), 0, wxEXPAND | wxALL, dlg.FromDIP(8));
    dlg.SetSizerAndFit(s);
    t->SetFocus();
    t->SetInsertionPoint(0);
    dlg.ShowModal();
}

// ------------------------------------------------------------------------------------
void MainFrame::loadSettings() {
    wxConfigBase* cfg = wxConfigBase::Get();
    settings_.inPort = cfg->Read("midi/in", "");
    settings_.outPort = cfg->Read("midi/out", "");
    settings_.channel = static_cast<int>(cfg->ReadLong("midi/channel", 0));
    settings_.deviceId = std::clamp(static_cast<int>(cfg->ReadLong("midi/device", 0)), 0, 127);
    settings_.logChannel = cfg->ReadBool("midi/logChannel", false);
    settings_.live = cfg->ReadBool("midi/live", false);
    editor_->setLive(settings_.live);
    // First run: no saved connection and no ports ever chosen in MIDI Settings.
    firstRun_ = !wxFileName::FileExists(ConnectionStore::filePath()) && settings_.inPort.empty() &&
                settings_.outPort.empty();
    if (!firstRun_) restoreSavedConnection();
    optionsInFile_ = ConnectionStore::loadOptions(options_);
    announcer_.setDelayMs(static_cast<int>(options_.announceDebounceSeconds * 1000.0 + 0.5));
    conn_.heartbeatMs = options_.heartbeatSeconds * 1000;
}

void MainFrame::restoreSavedConnection() {
    // The connection that last worked with the Voyager (settings.xml) takes priority over the
    // ports last chosen in MIDI Settings.
    SavedConnection saved;
    wxString error;
    if (!ConnectionStore::load(saved, error)) {
        if (!error.empty()) appendLog("! " + error);
        return;
    }
    lastSaved_ = saved;
    haveLastSaved_ = true;

    auto in = vy::findPort(vy::MidiIO::inputPorts(), saved.inputPort.utf8_string());
    auto out = vy::findPort(vy::MidiIO::outputPorts(), saved.outputPort.utf8_string());
    if (!in || !out) {
        wxString missing;
        if (!in) missing += "input \"" + saved.inputPort + "\"";
        if (!out) missing += wxString(missing.empty() ? "" : " and ") + "output \"" + saved.outputPort + "\"";
        const wxString msg = "The MIDI " + missing + " last used with the Voyager " + (in || out ? "is" : "are") +
                             " not available.";
        // Announce once the window is shown, so the screen reader speaks it.
        CallAfter([this, msg] { announceStatus(msg, true); });
        return;
    }
    settings_.inPort = wxString::FromUTF8(in->name);
    settings_.outPort = wxString::FromUTF8(out->name);
    settings_.channel = saved.channel;
    settings_.deviceId = saved.deviceId;
    appendLog("Restored the MIDI connection saved in " + ConnectionStore::filePath());
    if (!in->exact) appendLog("MIDI input \"" + saved.inputPort + "\" is now \"" + settings_.inPort + "\"");
    if (!out->exact) appendLog("MIDI output \"" + saved.outputPort + "\" is now \"" + settings_.outPort + "\"");
}

void MainFrame::saveConnection() {
    if (!ctx_.midi.inputOpen() || !ctx_.midi.outputOpen() || !conn_.connected()) return;
    SavedConnection c;
    c.inputPort = wxString::FromUTF8(ctx_.midi.inputName());
    c.outputPort = wxString::FromUTF8(ctx_.midi.outputName());
    c.channel = ctx_.channel;
    c.deviceId = ctx_.deviceId;
    // Nothing changed (but write the file once if it predates the options entries).
    if (haveLastSaved_ && c.sameAs(lastSaved_) && optionsInFile_) return;

    wxString error;
    if (!ConnectionStore::save(c, options_, error)) {
        appendLog("! Could not save the MIDI connection: " + error);
        return;
    }
    lastSaved_ = c;
    haveLastSaved_ = true;
    optionsInFile_ = true;
    // Keep the MIDI Settings dialog in step with the saved connection.
    settings_.inPort = c.inputPort;
    settings_.outPort = c.outputPort;
    saveSettings();
    appendLog("Saved the MIDI connection to " + ConnectionStore::filePath());
}

void MainFrame::saveSettings() {
    wxConfigBase* cfg = wxConfigBase::Get();
    cfg->Write("midi/in", settings_.inPort);
    cfg->Write("midi/out", settings_.outPort);
    cfg->Write("midi/channel", settings_.channel);
    cfg->Write("midi/device", settings_.deviceId);
    cfg->Write("midi/logChannel", settings_.logChannel);
    cfg->Write("midi/live", settings_.live);
    cfg->Flush();
}

void MainFrame::applyMidiSettings(bool showErrors) {
    librarian_->cancelTransfers();
    ctx_.queue.cancelAll();
    ctx_.channel = settings_.channel;
    ctx_.deviceId = static_cast<uint8_t>(settings_.deviceId);
    ctx_.logChannelMessages = settings_.logChannel;
    std::string err;
    wxString errors;
    if (!ctx_.midi.openInput(settings_.inPort.utf8_string(), err)) errors += U8(err) + "\n";
    err.clear();
    if (!ctx_.midi.openOutput(settings_.outPort.utf8_string(), err)) errors += U8(err) + "\n";
    if (!errors.empty()) {
        appendLog("! " + errors.Trim());
        if (!probing_) a11y::announce(this, errors.Trim());
        if (showErrors) wxMessageBox(errors, "MIDI", wxOK | wxICON_ERROR, this);
    }

    // Whenever the ports change, check that the Voyager answers.
    bool canCheck = ctx_.midi.inputOpen() && ctx_.midi.outputOpen();
    conn_.portsChanged(canCheck);
    if (probing_ && !canCheck) {
        // First-run search: this pair could not be opened, try the next one.
        CallAfter([this] { probeNext(); });
        updateStatus();
        return;
    }
    if (canCheck) {
        deviceText_ = "Voyager: checking...";
        checkConnection(AppContext::now());
    } else {
        deviceText_ = "Voyager: not connected";
        if (showErrors && errors.empty())
            announceStatus("Select both a MIDI input and a MIDI output to connect to the Voyager.", false);
    }
    updateStatus();
}

void MainFrame::checkConnection(int64_t now) {
    if (!conn_.checkDue(now, ctx_.queue.busy())) return;
    const bool heartbeat = conn_.isHeartbeat();
    conn_.checkSent(now);
    vy::TransferJob job;
    job.message = vy::sysex::requestPanel(ctx_.deviceId);
    job.expect = vy::sysex::Kind::PanelDump;
    job.timeoutMs = 2000;
    job.retries = 1;  // one retry before reporting "not found" / "lost"
    job.description = "Checking for the Voyager";
    // Routine checks are kept out of the MIDI log.
    ctx_.quietConnectionCheck = heartbeat;
    job.onDone = [this](const vy::sysex::Message* m) {
        ctx_.quietConnectionCheck = false;
        int64_t t = AppContext::now();
        handleConnectionEvent(m ? conn_.onReply(t) : conn_.onNoReply(t));
    };
    ctx_.queue.add(std::move(job));
}

void MainFrame::handleConnectionEvent(vy::ConnectionMonitor::Event ev) {
    using Ev = vy::ConnectionMonitor::Event;
    switch (ev) {
        case Ev::Connected:
        case Ev::Reconnected:
            deviceText_ = wxString::Format("Voyager connected (device ID %d)", ctx_.deviceId + 1);
            announceStatus(ev == Ev::Reconnected ? wxString("Voyager reconnected.") : wxString("Voyager connected."),
                           false);
            if (probing_) {
                probing_ = false;
                appendLog("First run: found the Voyager on MIDI input \"" + U8(ctx_.midi.inputName()) +
                          "\" and output \"" + U8(ctx_.midi.outputName()) + "\"");
            }
            // Remember the ports that work, for the next start.
            saveConnection();
            break;
        case Ev::NotFound:
            deviceText_ = "Voyager: not found";
            if (probing_) {
                // First-run search: no answer on this pair; try the next one quietly.
                appendLog("No reply on MIDI input \"" + U8(ctx_.midi.inputName()) + "\" and output \"" +
                          U8(ctx_.midi.outputName()) + "\"");
                CallAfter([this] { probeNext(); });
                break;
            }
            announceStatus(wxString::Format("No Voyager answered on the selected MIDI ports. Check both MIDI cables, "
                                            "that RECEIVE PRESETS is enabled on the Voyager, and that its SysEx "
                                            "device ID is %d.",
                                            ctx_.deviceId + 1),
                           true);
            break;
        case Ev::Lost:
            deviceText_ = "Voyager: connection lost";
            announceStatus("Connection to the Voyager lost.", true);
            break;
        case Ev::None: break;
    }
    updateStatus();
}

void MainFrame::announceStatus(const wxString& message, bool problem) {
    appendLog((problem ? "! " : "") + message);
    SetStatusText(message, 0);
    a11y::announce(this, message);
}

// ---- First run: look for the Voyager ----------------------------------------------------
void MainFrame::startFirstRunSearch() {
    probePairs_ = vy::voyagerPortPairs(vy::MidiIO::inputPorts(), vy::MidiIO::outputPorts());
    probeIndex_ = 0;
    if (probePairs_.empty()) {
        applyMidiSettings(false);  // nothing to open
        CallAfter([this] {
            announceStatus("No likely MIDI ports for the Voyager were found. Choose its ports in MIDI > Settings.", true);
        });
        return;
    }
    appendLog(wxString::Format("First run: looking for the Voyager on %zu MIDI port pair(s)", probePairs_.size()));
    probing_ = true;
    probeNext();
}

void MainFrame::probeNext() {
    if (!probing_) return;
    if (probeIndex_ >= probePairs_.size()) {
        // Every candidate was tried without an answer.
        probing_ = false;
        settings_.inPort.clear();
        settings_.outPort.clear();
        applyMidiSettings(false);
        announceStatus("The Voyager did not answer on any likely MIDI ports. Check that RECEIVE PRESETS is enabled "
                       "on the Voyager, then choose its ports in MIDI > Settings.",
                       true);
        return;
    }
    const vy::PortPair& p = probePairs_[probeIndex_++];
    settings_.inPort = wxString::FromUTF8(p.input);
    settings_.outPort = wxString::FromUTF8(p.output);
    appendLog("Trying MIDI input \"" + settings_.inPort + "\" and output \"" + settings_.outPort + "\"");
    applyMidiSettings(false);
}

void MainFrame::cancelFirstRunSearch() {
    if (!probing_) return;
    probing_ = false;
    appendLog("First-run port search cancelled");
}

void MainFrame::showMidiSettings() {
    cancelFirstRunSearch();  // the user is choosing ports
    MidiSettingsDialog dlg(this, settings_);
    if (dlg.ShowModal() != wxID_OK) return;
    if (dlg.settings().live != settings_.live) editor_->setLive(dlg.settings().live);  // changed here: it applies now too
    settings_ = dlg.settings();
    saveSettings();
    applyMidiSettings(true);
}

void MainFrame::updateStatus() {
    wxString in = ctx_.midi.inputOpen() ? U8(ctx_.midi.inputName()) : wxString("none");
    wxString out = ctx_.midi.outputOpen() ? U8(ctx_.midi.outputName()) : wxString("none");
    SetStatusText(wxString::Format("In: %s   Out: %s   Ch %d", in, out, ctx_.channel + 1), 1);
    SetStatusText(deviceText_, 2);
}

void MainFrame::appendLog(const wxString& s) {
    if (!log_) return;
    if (log_->GetLastPosition() > 400000) log_->Remove(0, 200000);
    log_->AppendText(wxDateTime::UNow().Format("%H:%M:%S.%l  ") + s + "\n");
    if (s.StartsWith("!")) SetStatusText(s.Mid(2), 0);
}

// ------------------------------------------------------------------------------------
void MainFrame::onMidiIn(vy::Bytes msg) {
    if (closing_ || msg.empty()) return;
    if (msg[0] == vy::sysex::kStart) {
        auto parsed = vy::sysex::parse(msg);
        const bool quiet = parsed && ctx_.quietConnectionCheck && parsed->kind == vy::sysex::Kind::PanelDump;
        if (!quiet) appendLog("< " + U8(vy::sysex::toHex(msg)));
        if (parsed) onSysex(*parsed);
        return;
    }
    if (ctx_.logChannelMessages) appendLog("< " + U8(vy::sysex::toHex(msg)));
    const uint8_t type = msg[0] & 0xF0;
    if (type == 0xB0 || type == 0xC0) editor_->onChannelMessage(msg);
}

// The Voyager puts its device ID in everything it sends: if it differs from the setting,
// requests would be ignored, so use the synth's.
void MainFrame::adoptDeviceId(const vy::sysex::Message& msg) {
    if (msg.deviceId == ctx_.deviceId) return;
    ctx_.deviceId = msg.deviceId;
    settings_.deviceId = msg.deviceId;
    saveSettings();
    announceStatus(wxString::Format("The Voyager uses SysEx device ID %d; the MIDI settings were updated.",
                                    msg.deviceId + 1),
                   false);
}

void MainFrame::onSysex(const vy::sysex::Message& msg) {
    using vy::sysex::Kind;
    const int64_t now = AppContext::now();
    const bool fromVoyager = msg.kind == Kind::PanelDump || msg.kind == Kind::PresetDump || msg.kind == Kind::BankDump;
    if (!fromVoyager) return;  // requests, OS data, other devices
    adoptDeviceId(msg);
    conn_.onTraffic(now);  // any dump shows the Voyager is alive
    if (ctx_.queue.onMessage(msg, now)) return;  // a reply to one of our requests

    // Dumps the synth sends on its own (Master Mode SEND PANEL SOUND / SEND PRESET(S)).
    switch (msg.kind) {
        case Kind::PanelDump: {
            // A connection check that timed out may still be answered.
            if (now - conn_.lastSent() < kLateReplyMs) return;
            vy::Preset p = vy::Preset::fromData(msg.data);
            ctx_.postAnnouncement("sysex:panel", "Panel sound received: " + U8(p.name()));
            editor_->onPanelReceived(p, true);
            book_->SetSelection(0);
            break;
        }
        case Kind::PresetDump: {
            vy::Preset p = vy::Preset::fromData(msg.data);
            ctx_.postAnnouncement(wxString::Format("sysex:preset:%d", msg.program),
                                  wxString::Format("Preset %d received: ", msg.program + 1) + U8(p.name()));
            librarian_->onPresetReceived(msg);
            break;
        }
        case Kind::BankDump: librarian_->onBankReceived(msg); break;
        default: break;
    }
}

void MainFrame::onTimer(wxTimerEvent&) {
    int64_t now = AppContext::now();
    checkConnection(now);  // port-change checks and heartbeats
    ctx_.queue.tick(now);
    editor_->flushLive();
}

// ------------------------------------------------------------------------------------
void MainFrame::checkConnectionNow() {
    if (probing_) return;  // the first-run search is already checking ports
    if (!(ctx_.midi.inputOpen() && ctx_.midi.outputOpen())) {
        announceStatus("Select both a MIDI input and a MIDI output first (MIDI > Settings).", true);
        return;
    }
    conn_.requestCheck();
    checkConnection(AppContext::now());
}

void MainFrame::updateTitle() {
    const wxString path = librarian_->filePath();
    SetTitle(path.empty() ? wxString(kTitle) : wxString(kTitle) + " - " + wxFileName(path).GetFullName());
}

void MainFrame::fileNew() {
    if (librarian_->dirty() && wxMessageBox("Discard changes to the current library?", "New library",
                                            wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    librarian_->newLibrary();
    updateTitle();
}

void MainFrame::fileOpen() {
    if (librarian_->dirty() && wxMessageBox("Discard changes to the current library?", "Open library",
                                            wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    wxFileDialog dlg(this, "Open library", "", "", kSyxWildcard, wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    if (librarian_->openLibrary(dlg.GetPath())) {
        updateTitle();
        book_->SetSelection(1);
    }
}

bool MainFrame::fileSave(bool saveAs) {
    wxString path = librarian_->filePath();
    if (saveAs || path.empty()) {
        wxFileDialog dlg(this, "Save library", "", "voyager-library.syx", kSyxWildcard, wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dlg.ShowModal() != wxID_OK) return false;
        path = dlg.GetPath();
    }
    if (!librarian_->saveLibrary(path)) return false;
    updateTitle();
    return true;
}

void MainFrame::importIntoBank() {
    wxFileDialog dlg(this, wxString::Format("Import into bank %c", vy::Library::bankLetter(librarian_->targetBank())),
                     "", "", kSyxWildcard, wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    if (librarian_->importIntoBank(dlg.GetPath())) book_->SetSelection(1);
}

void MainFrame::mergeLibrary() {
    wxFileDialog dlg(this, "Merge library", "", "", kSyxWildcard, wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    if (librarian_->mergeLibrary(dlg.GetPath())) book_->SetSelection(1);
}

void MainFrame::exportBank() {
    const char letter = vy::Library::bankLetter(librarian_->targetBank());
    wxFileDialog dlg(this, wxString::Format("Export bank %c", letter), "", wxString::Format("voyager-bank-%c.syx", letter),
                     kSyxWildcard, wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;
    librarian_->exportBank(dlg.GetPath());
}

void MainFrame::importPreset() {
    wxFileDialog dlg(this, "Import preset", "", "", kSyxWildcard, wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) return;
    vy::Bytes data;
    std::string err;
    if (!vy::readFileBytes(dlg.GetPath().utf8_string(), data, err)) {
        wxMessageBox(U8(err), "Import", wxOK | wxICON_ERROR, this);
        return;
    }
    for (const auto& m : vy::sysex::split(data)) {
        auto msg = vy::sysex::parse(m);
        if (msg && (msg->kind == vy::sysex::Kind::PanelDump || msg->kind == vy::sysex::Kind::PresetDump)) {
            if (editor_->dirty() && wxMessageBox("Discard changes to the sound in the editor?", "Import",
                                                 wxYES_NO | wxICON_QUESTION, this) != wxYES)
                return;
            editor_->loadPreset(vy::Preset::fromData(msg->data), wxFileName(dlg.GetPath()).GetFullName(), false);
            book_->SetSelection(0);
            return;
        }
    }
    wxMessageBox("No Voyager panel or preset dump found in the file.", "Import", wxOK | wxICON_WARNING, this);
}

bool MainFrame::exportPreset() {
    vy::Preset p = editor_->preset();
    wxString def = p.name().empty() ? wxString("preset") : U8(p.name());
    def.Replace("/", "-");
    def.Replace("\\", "-");
    wxFileDialog dlg(this, "Export preset", "", def + ".syx", kSyxWildcard, wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return false;
    std::string err;
    // A panel dump: loading it on a Voyager auditions it without overwriting a preset.
    if (!vy::writeFileBytes(dlg.GetPath().utf8_string(), vy::sysex::panelDump(ctx_.deviceId, p.data()), err)) {
        wxMessageBox(U8(err), "Export", wxOK | wxICON_ERROR, this);
        return false;
    }
    appendLog("Exported the editor's sound to " + dlg.GetPath());
    return true;
}

// Asks once about everything unsaved. False: stay open, because something was to be saved and was not.
bool MainFrame::saveChangesHandled() {
    wxArrayString what;
    if (librarian_->dirty()) what.Add("the library");
    if (editor_->dirty()) what.Add("the sound in the editor");
    if (what.empty()) return true;
    wxString list = what[0];
    for (size_t i = 1; i < what.size(); ++i) list += (i + 1 == what.size() ? " and " : ", ") + what[i];
    const int answer =
        wxMessageBox("Save changes to " + list + "?", "Save changes", wxYES_NO | wxCANCEL | wxICON_QUESTION, this);
    if (answer == wxNO) return true;
    if (answer != wxYES) return false;  // Cancel, or Escape: go back to the program
    if (librarian_->dirty() && !fileSave(false)) return false;
    if (editor_->dirty() && !exportPreset()) return false;
    return true;
}

void MainFrame::onClose(wxCloseEvent& e) {
    if (e.CanVeto() && !saveChangesHandled()) {
        e.Veto();
        return;
    }
    closing_ = true;
    timer_.Stop();
    ctx_.queue.cancelAll();
    ctx_.midi.setReceiveCallback(nullptr);
    ctx_.midi.setProgressCallback(nullptr);
    Destroy();
}
