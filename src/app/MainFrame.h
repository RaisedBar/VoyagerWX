#pragma once

#include <wx/splitter.h>
#include <wx/wx.h>

#include <vector>

#include "AccessibleNotebook.h"
#include "AppContext.h"
#include "ChangeAnnouncer.h"
#include "Connection.h"
#include "ConnectionStore.h"
#include "MidiSettingsDialog.h"
#include "PortMatch.h"

class EditorPanel;
class LibrarianPanel;

class MainFrame : public wxFrame {
public:
    MainFrame();
    ~MainFrame() override;

private:
    void buildMenu();
    void loadSettings();
    void restoreSavedConnection();  // ports from settings.xml (last working connection)
    void saveConnection();          // write settings.xml after a successful connection
    // First run: try likely port pairs until the Voyager answers.
    void startFirstRunSearch();
    void probeNext();
    void cancelFirstRunSearch();
    void saveSettings();
    void applyMidiSettings(bool showErrors);
    void updateStatus();

    void onMidiIn(vy::Bytes msg);
    void onSysex(const vy::sysex::Message& msg);
    void adoptDeviceId(const vy::sysex::Message& msg);
    void onTimer(wxTimerEvent&);
    void onClose(wxCloseEvent& e);
    bool saveChangesHandled();  // the question when closing

    void fileNew();
    void fileOpen();
    bool fileSave(bool saveAs);
    void importIntoBank();
    void mergeLibrary();
    void exportBank();
    void importPreset();
    bool exportPreset();
    void checkConnectionNow();
    void checkConnection(int64_t now);
    void handleConnectionEvent(vy::ConnectionMonitor::Event ev);
    // Show in the status bar and log, and ask the screen reader to speak it.
    void announceStatus(const wxString& message, bool problem);
    void showMidiSettings();
    void appendLog(const wxString& s);
    void showShortcuts();
    void updateTitle();

    AppContext ctx_;
    vy::ConnectionMonitor conn_;
    SavedConnection lastSaved_;
    bool haveLastSaved_ = false;
    AppOptions options_;               // from settings.xml
    bool optionsInFile_ = false;       // settings.xml already holds the options
    ChangeAnnouncer announcer_{this};  // speaks parameter changes received from the synth
    bool firstRun_ = false;
    bool probing_ = false;
    std::vector<vy::PortPair> probePairs_;
    size_t probeIndex_ = 0;
    MidiSettings settings_;
    wxSplitterWindow* splitter_ = nullptr;
    AccessibleNotebook* book_ = nullptr;
    EditorPanel* editor_ = nullptr;
    LibrarianPanel* librarian_ = nullptr;
    wxTextCtrl* log_ = nullptr;
    wxTimer timer_;
    wxString deviceText_ = "Voyager: unknown";
    bool closing_ = false;
};
