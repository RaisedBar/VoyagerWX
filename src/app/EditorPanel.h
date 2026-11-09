// Preset editor: one notebook page per section of the Voyager, plus a raw "All parameters" page.
#pragma once

#include <wx/notebook.h>
#include <wx/wx.h>

#include <map>
#include <vector>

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
    vy::Preset preset() const { return preset_; }
    wxString origin() const { return origin_; }

    bool dirty() const { return dirty_; }
    void setClean() {
        dirty_ = false;
        updateTitle();
    }

    void requestPanel();
    void sendPanel();
    void initPreset();

    // Messages routed from the main frame.
    // A panel dump the Voyager sent on its own (SEND PANEL SOUND), or in reply to "Get panel".
    void onPanelReceived(const vy::Preset& p, bool unsolicited);
    void onChannelMessage(const vy::Bytes& msg);

    // Call periodically: sends coalesced CC changes and the delayed panel dump.
    void flushLive();
    // Select editor page 'index' (0 = first section) and move focus to it.
    bool showPage(int index);
    int pageCount() const;
    // Focus the section tabs (when switching to the editor with a shortcut).
    void takeFocus();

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
    void announceCc(const vy::ParamDef* def, int value, int cc, int ccValue);

    AppContext& ctx_;
    vy::Preset preset_;
    PresetModel model_{*this};
    wxString origin_ = "Init";
    bool dirty_ = false;

    wxTextCtrl* name_ = nullptr;
    wxStaticText* originText_ = nullptr;
    wxCheckBox* live_ = nullptr;
    wxCheckBox* follow_ = nullptr;
    wxNotebook* book_ = nullptr;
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
