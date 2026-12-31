// Preset editor: one notebook page per section of the Voyager, plus a raw "All parameters" page.
#pragma once

#include <wx/wx.h>

#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "AccessibleNotebook.h"
#include "EditHistory.h"
#include "Library.h"
#include "ParamControls.h"
#include "Preset.h"
#include "SysEx.h"

struct AppContext;
class AllParamsGrid;

class EditorPanel : public wxPanel {
public:
    EditorPanel(wxWindow* parent, AppContext& ctx);

    // Replace the edited sound. 'origin' is shown to the user (e.g. "Library C005").
    void loadPreset(const vy::Preset& p, const wxString& origin, bool sendToSynth);
    // The edited sound (also while Compare shows the original).
    vy::Preset preset() const { return comparing_ ? edited_ : preset_; }
    wxString origin() const { return origin_; }

    bool dirty() const { return dirty_; }
    // The sound was stored: it becomes the original that Compare shows.
    void setClean();

    // Undo and redo (Ctrl+Z, Ctrl+Y) of changes to the sound, made in the editor or with the
    // synth's own controls. Each says what it changed back.
    void undo();
    void redo();
    // Menu labels such as "Undo Filter, Cutoff".
    wxString undoLabel() const;
    wxString redoLabel() const;
    // Compare (F6): show the original sound (as loaded, or as last stored) instead of the
    // edited one, and back. With Live on, the synth plays what is shown.
    void toggleCompare();
    // Find Setting (Ctrl+F): search the settings by name and go to one.
    void findSettingDialog();
    // The library that Copy Pot Map or Axis can copy from.
    void setLibrary(const vy::Library* library) { library_ = library; }
    // Copy a pot map or touch surface axis onto another (Ctrl+Shift+P).
    void copyGroupDialog();
    // Randomise (Ctrl+R): change the settings of the chosen sections at random.
    void randomiseDialog();
    bool comparing() const { return comparing_; }

    void requestPanel();
    void sendPanel();
    void initPreset();

    // Messages routed from the main frame.
    // A panel dump the Voyager sent on its own (SEND PANEL SOUND), or in reply to "Get panel".
    void onPanelReceived(const vy::Preset& p, bool unsolicited);
    void onChannelMessage(const vy::Bytes& msg);

    // Call periodically: sends coalesced CC changes and the delayed panel dump.
    void flushLive();
    void setLive(bool on) { live_->SetValue(on); }
    // Say the name of editor page 'index' (0 = first section), then show it and move focus into it.
    bool showPage(int index);
    int pageCount() const;

private:
    class PresetModel : public ParamModel {
    public:
        explicit PresetModel(EditorPanel& e) : e_(e) {}
        int getValue(const vy::ParamDef& def) const override { return e_.preset_.get(def); }
        void setValue(const vy::ParamDef& def, int value) override { e_.userChanged(def, value); }

    private:
        EditorPanel& e_;
    };

    void userChanged(const vy::ParamDef& def, int value);
    void refreshAll();
    void refreshParam(int id);
    void updateTitle();
    void buildVisiblePages();
    void schedulePanelDump();
    void queuePanelDump();  // send the sound shown now
    void showName();
    // Shows 'p' and, with Live on, sends what differs from the sound shown before.
    void showPreset(const vy::Preset& p);
    // "Filter, Cutoff, 64" for one change ('withValue': its value in 'to'), or "3 changes".
    static wxString describeChange(const vy::Preset& from, const vy::Preset& to, bool withValue);
    // While comparing: says that edits must wait, and returns true.
    bool blockWhileComparing();
    void leaveCompare(const wxString& message);
    // Makes 'p' the edited sound, as one undo step, and with Live on sends the changes. Returns
    // how many settings changed.
    int applyEdit(const vy::Preset& p);
    void announceCc(const vy::ParamDef* def, int value, int cc, int ccValue);

    AppContext& ctx_;
    const vy::Library* library_ = nullptr;
    vy::Preset preset_;
    PresetModel model_{*this};
    wxString origin_ = "Init";
    bool dirty_ = false;
    vy::EditHistory history_;
    uint32_t toolKey_ = 0;  // a new undo key for each copy or randomise, so that they never merge
    std::mt19937 rng_{std::random_device{}()};
    // The choices made in Randomise, kept while the program runs.
    std::set<std::string> randomSections_{"Oscillators", "Mixer", "Filter and envelopes", "Modulation"};
    int randomAmount_ = 1;
    vy::Preset original_;  // as loaded or last stored, shown by Compare
    vy::Preset edited_;    // the edited sound while Compare shows the original
    bool comparing_ = false;

    wxTextCtrl* name_ = nullptr;
    wxStaticText* originText_ = nullptr;
    wxCheckBox* live_ = nullptr;
    wxCheckBox* follow_ = nullptr;
    AccessibleNotebook* book_ = nullptr;
    std::vector<ParamPage*> pages_;
    AllParamsGrid* allGrid_ = nullptr;
    bool settingName_ = false;

    // Live transmission: CC values waiting to be sent (per parameter), and a panel dump
    // for changes that have no CC (sent once edits pause).
    std::map<int, int> pendingCc_;
    int64_t panelDumpDue_ = 0;  // 0 = none
    // Program change received: fetch the new sound at this time (0 = none).
    int64_t followDue_ = 0;
    vy::CcParser parser_;
};
