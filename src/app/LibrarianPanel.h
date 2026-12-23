// Librarian: browse the 7 banks x 128 presets, transfer presets to/from the synth and files.
#pragma once

#include <wx/wx.h>

#include <vector>

#include "Library.h"
#include "TransferReport.h"

struct AppContext;
class EditorPanel;
class TableView;

class LibrarianPanel : public wxPanel {
public:
    LibrarianPanel(wxWindow* parent, AppContext& ctx, EditorPanel& editor);

    vy::Library& library() { return lib_; }
    wxWindow* listControl() const;  // the control to focus when the tab is first shown
    bool dirty() const { return dirty_; }
    const wxString& filePath() const { return path_; }
    // Ctrl+F on this tab: moves to the Find box.
    void focusSearch();
    // The bank shown (0-6), or -1 when all banks are shown.
    int shownBank() const;
    // The bank that presets without a bank (files from other tools, unsolicited dumps) go to.
    int targetBank() const;

    // File operations (called from the main frame's menu).
    bool newLibrary();
    bool openLibrary(const wxString& path);
    bool saveLibrary(const wxString& path);
    bool importIntoBank(const wxString& path);  // add a file's presets to the target bank
    bool mergeLibrary(const wxString& path);    // add a file's presets without replacing any
    bool exportBank(const wxString& path);      // the target bank, for other SysEx tools

    // Dumps the synth sent on its own (SEND PRESET(S) in Master Mode).
    void onPresetReceived(const vy::sysex::Message& msg);
    void onBankReceived(const vy::sysex::Message& msg);
    void refreshList();
    // Stops the librarian's transfers and says how many were done. False if none are running.
    bool cancelTransfers();

private:
    std::vector<int> selectedSlots() const;
    void updateListName();
    void moveToList();  // from the Find box

    void queueBankSelect(int bank, int program);
    void fetchPresets(const std::vector<int>& slots);
    void fetchBankDump();
    void sendPresets(const std::vector<int>& slots);
    void audition();
    void loadIntoEditor();
    void storeFromEditor();
    void rename();
    void toggleFavourite();
    void clearSlots();
    void copy();
    void paste();
    void recallOnSynth();
    bool checkPorts(bool needInput);  // false (and says why) if a needed MIDI port is not open
    void startProgress();  // call after queuing the jobs
    void updateProgress();
    void markDirty();
    bool fillBank(int bank, const std::vector<vy::Bytes>& presets, const wxString& what);
    wxString statusText(int slot) const;

    AppContext& ctx_;
    EditorPanel& editor_;
    vy::Library lib_;
    bool dirty_ = false;
    wxString path_;
    std::vector<vy::Slot> clipboard_;

    wxChoice* bankFilter_ = nullptr;
    wxTextCtrl* search_ = nullptr;
    wxChoice* sort_ = nullptr;
    wxCheckBox* favouritesOnly_ = nullptr;
    TableView* list_ = nullptr;
    std::vector<int> rows_;  // the slot on each row of the list, from vy::findSlots
    wxString listName_;
    wxCheckBox* selectBank_ = nullptr;
    wxCheckBox* verify_ = nullptr;
    wxGauge* gauge_ = nullptr;
    wxStaticText* progressText_ = nullptr;
    wxButton* cancel_ = nullptr;
    wxTimer progressTimer_;
    vy::TransferReport report_;  // the transfers running, announced when they finish
};
