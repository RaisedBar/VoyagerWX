// Data-driven parameter widgets and pages built from vy::ParamTable.
#pragma once

#include <wx/scrolwin.h>
#include <wx/wx.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "Params.h"

class EnvelopeView;

// Source of values for a set of controls (the edited preset).
class ParamModel {
public:
    virtual ~ParamModel() = default;
    virtual int getValue(const vy::ParamDef& def) const = 0;
    // Called when the user changes a control.
    virtual void setValue(const vy::ParamDef& def, int value) = 0;
};

// One editable parameter.
class ParamWidget {
public:
    ParamWidget(const vy::ParamDef& def, ParamModel& model) : def_(def), model_(model) {}
    virtual ~ParamWidget() = default;

    const vy::ParamDef& def() const { return def_; }
    // Update the control from the model (does not notify the model).
    virtual void refresh() = 0;
    // The control that takes the focus.
    virtual wxWindow* window() const = 0;

    // Create the widget for 'def' as child of 'parent', added to 'sizer' (the label is
    // added by the caller).
    static std::unique_ptr<ParamWidget> create(wxWindow* parent, wxSizer* sizer, const vy::ParamDef& def,
                                               ParamModel& model, const wxString& accessibleName);

protected:
    void commit(int value);
    std::function<void()> afterCommit_;
    friend class ParamPage;

    const vy::ParamDef& def_;
    ParamModel& model_;
};

// Description read by screen readers after the name: range and how the value is sent.
wxString describeParam(const vy::ParamDef& d);

// A scrolling page of grouped parameter controls.
class ParamPage : public wxScrolledWindow {
public:
    ParamPage(wxWindow* parent, const std::string& page, ParamModel& model);

    void refreshAll();
    void refreshParam(int id);
    bool empty() const { return groups_.empty(); }
    const std::string& page() const { return page_; }
    // The control for parameter 'id' (building the page first), or nullptr if it is not here.
    wxWindow* controlFor(int id);
    void ensureBuilt();  // create the controls (done automatically when first shown)

private:
    void buildGroup(wxSizer* wrap, const std::string& group, std::vector<const vy::ParamDef*>& defs);
    void addWidget(wxWindow* parent, wxSizer* sz, const vy::ParamDef& def);
    void updateViews();

    std::string page_;
    ParamModel& model_;
    bool built_ = false;
    std::vector<std::string> groups_;
    std::map<std::string, std::vector<const vy::ParamDef*>> byGroup_;
    std::vector<std::unique_ptr<ParamWidget>> widgets_;
    std::multimap<int, ParamWidget*> byId_;
    std::vector<EnvelopeView*> views_;
};
