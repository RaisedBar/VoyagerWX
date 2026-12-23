#include "TableView.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include <algorithm>

#include "Accessibility.h"

// VY_TABLE_USE_DATAVIEW can be defined to test the wxDataViewCtrl backend on Windows.
#if defined(__WXMSW__) && !defined(VY_TABLE_USE_DATAVIEW)
#define VY_TABLE_LISTCTRL 1
#include <wx/listctrl.h>
#else
#define VY_TABLE_LISTCTRL 0
#include <wx/dataview.h>
#endif

namespace {
// The control under 'root' (not inside 'skip') whose label has the mnemonic 'key' ("&Save"
// for S), if it is shown and enabled.
wxWindow* findMnemonic(wxWindow* root, wxWindow* skip, wxChar key) {
    for (wxWindow* child : root->GetChildren()) {
        if (child == skip || child->IsTopLevel() || !child->IsShown()) continue;
        if (dynamic_cast<wxControl*>(child) && child->IsEnabled()) {
            const wxString label = child->GetLabel();
            for (size_t i = 0; i + 1 < label.length(); ++i) {
                if (label[i] != '&') continue;
                if (label[i + 1] == '&') {
                    ++i;
                    continue;
                }
                if (wxToupper(label[i + 1]) == key) return child;
                break;
            }
        }
        if (wxWindow* found = findMnemonic(child, skip, key)) return found;
    }
    return nullptr;
}

}  // namespace

bool activateMnemonic(wxWindow* page, wxWindow* skip, wxChar key) {
    wxWindow* target = findMnemonic(page, skip, key);
    if (!target) return false;
    if (auto* button = dynamic_cast<wxButton*>(target)) {
        wxCommandEvent click(wxEVT_BUTTON, button->GetId());
        click.SetEventObject(button);
        button->ProcessWindowEvent(click);
    } else if (auto* check = dynamic_cast<wxCheckBox*>(target)) {
        check->SetFocus();
        check->SetValue(!check->GetValue());
        wxCommandEvent toggled(wxEVT_CHECKBOX, check->GetId());
        toggled.SetEventObject(check);
        toggled.SetInt(check->GetValue() ? 1 : 0);
        check->ProcessWindowEvent(toggled);
    } else if (dynamic_cast<wxStaticText*>(target)) {
        for (wxWindow* next = target->GetNextSibling(); next; next = next->GetNextSibling())
            if (next->IsShown() && next->IsEnabled() && next->CanAcceptFocus()) {
                next->SetFocus();
                break;
            } else if (next->IsShown() && next->IsEnabled() && !next->GetChildren().empty()) {
                next->SetFocus();  // a panel, such as a TableView: focus goes to its control
                break;
            }
    } else {
        target->SetFocus();
    }
    return true;
}

#if VY_TABLE_LISTCTRL
// ---------------------------------------------------------------------------------------
// Windows: virtual wxListCtrl (native ListView)
// ---------------------------------------------------------------------------------------
namespace {
class VirtualList : public wxListCtrl {
public:
    // 'visible' maps displayed column index -> logical column index.
    VirtualList(wxWindow* parent, bool multi, TableView::TextFn* text, std::vector<int>* visible)
        : wxListCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                     wxLC_REPORT | wxLC_VIRTUAL | (multi ? 0 : wxLC_SINGLE_SEL)),
          text_(text),
          visible_(visible) {}
    wxString OnGetItemText(long item, long column) const override {
        if (column < 0 || column >= static_cast<long>(visible_->size())) return {};
        return (*text_)(item, (*visible_)[column]);
    }

private:
    TableView::TextFn* text_;
    std::vector<int>* visible_;
};
}  // namespace

struct TableView::Impl {
    VirtualList* list = nullptr;
    std::vector<TableView::Column> columns;
    std::vector<int> visible;  // logical indices of the displayed columns
};

TableView::TableView(wxWindow* parent, const std::vector<Column>& columns, bool multiSelect, TextFn text,
                     const wxString& accessibleName, const wxString& accessibleDescription)
    : wxPanel(parent), impl_(new Impl), text_(std::move(text)) {
    impl_->columns = columns;
    impl_->list = new VirtualList(this, multiSelect, &text_, &impl_->visible);
    for (size_t i = 0; i < columns.size(); ++i) {
        impl_->list->AppendColumn(columns[i].title, wxLIST_FORMAT_LEFT, FromDIP(columns[i].width));
        impl_->visible.push_back(static_cast<int>(i));
    }
    impl_->list->EnableAlternateRowColours();
    ctrl_ = impl_->list;
    impl_->list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent&) { if (onSelectionChanged) onSelectionChanged(); });
    impl_->list->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&) { if (onSelectionChanged) onSelectionChanged(); });
    impl_->list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent&) { if (onActivated) onActivated(); });

#else
// ---------------------------------------------------------------------------------------
// macOS / GTK: wxDataViewCtrl with a virtual list model (native table view)
// ---------------------------------------------------------------------------------------
namespace {
class VirtualModel : public wxDataViewVirtualListModel {
public:
    explicit VirtualModel(TableView::TextFn* text) : wxDataViewVirtualListModel(0), text_(text) {}
    void GetValueByRow(wxVariant& variant, unsigned row, unsigned col) const override {
        variant = (*text_)(static_cast<long>(row), static_cast<int>(col));
    }
    bool SetValueByRow(const wxVariant&, unsigned, unsigned) override { return false; }

private:
    TableView::TextFn* text_;
};
}  // namespace

struct TableView::Impl {
    wxDataViewCtrl* view = nullptr;
    VirtualModel* model = nullptr;
};

TableView::TableView(wxWindow* parent, const std::vector<Column>& columns, bool multiSelect, TextFn text,
                     const wxString& accessibleName, const wxString& accessibleDescription)
    : wxPanel(parent), impl_(new Impl), text_(std::move(text)) {
    impl_->view = new wxDataViewCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                     (multiSelect ? wxDV_MULTIPLE : wxDV_SINGLE) | wxDV_ROW_LINES);
    impl_->model = new VirtualModel(&text_);
    impl_->view->AssociateModel(impl_->model);
    impl_->model->DecRef();  // the control holds the reference
    unsigned col = 0;
    for (const auto& c : columns)
        impl_->view->AppendTextColumn(c.title, col++, wxDATAVIEW_CELL_INERT, FromDIP(c.width),
                                      wxALIGN_LEFT, wxDATAVIEW_COL_RESIZABLE);
    ctrl_ = impl_->view;
    impl_->view->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, [this](wxDataViewEvent&) { if (onSelectionChanged) onSelectionChanged(); });
    impl_->view->Bind(wxEVT_DATAVIEW_ITEM_ACTIVATED, [this](wxDataViewEvent&) { if (onActivated) onActivated(); });
#endif

    // Common part of the constructor.
    a11y::setName(ctrl_, accessibleName);
    if (!accessibleDescription.empty()) a11y::setDescription(ctrl_, accessibleDescription);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(ctrl_, 1, wxEXPAND);
    SetSizer(sizer);
    // Key handling: wxEVT_CHAR_HOOK propagates from the focused control up to its parents.
    Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
        if (onKey && onKey(e)) return;
        e.Skip();
    });
}

TableView::~TableView() { delete impl_; }

#if VY_TABLE_LISTCTRL

void TableView::setRowCount(long rows) {
    rows_ = rows;
    impl_->list->SetItemCount(rows);
    impl_->list->Refresh();
}

void TableView::refreshRow(long row) {
    if (row >= 0 && row < rows_) impl_->list->RefreshItem(row);
}

void TableView::refreshAll() { impl_->list->Refresh(); }

void TableView::setVisibleColumns(const std::vector<int>& columns) {
    if (columns == impl_->visible) return;
    // Columns are removed (not just narrowed) so screen readers do not announce them.
    impl_->list->Freeze();
    impl_->list->DeleteAllColumns();
    impl_->visible.clear();
    for (int c : columns) {
        if (c < 0 || c >= static_cast<int>(impl_->columns.size())) continue;
        impl_->list->AppendColumn(impl_->columns[c].title, wxLIST_FORMAT_LEFT, FromDIP(impl_->columns[c].width));
        impl_->visible.push_back(c);
    }
    impl_->list->Thaw();
    impl_->list->Refresh();
}

std::vector<long> TableView::selectedRows() const {
    std::vector<long> v;
    long item = -1;
    while ((item = impl_->list->GetNextItem(item, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED)) != -1) v.push_back(item);
    return v;
}

void TableView::selectRows(const std::vector<long>& rows) {
    for (long r : selectedRows()) impl_->list->SetItemState(r, 0, wxLIST_STATE_SELECTED);
    if (rows_ == 0) return;
    for (long r : rows) impl_->list->SetItemState(r, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
    const long focus = rows.empty() ? 0 : rows.front();
    impl_->list->SetItemState(focus, wxLIST_STATE_FOCUSED, wxLIST_STATE_FOCUSED);
    impl_->list->EnsureVisible(focus);
}

#else

void TableView::setRowCount(long rows) {
    rows_ = rows;
    impl_->model->Reset(static_cast<unsigned>(rows));
}

void TableView::refreshRow(long row) {
    if (row >= 0 && row < rows_) impl_->model->RowChanged(static_cast<unsigned>(row));
}

void TableView::refreshAll() {
    std::vector<long> sel = selectedRows();
    impl_->model->Reset(static_cast<unsigned>(rows_));
    wxDataViewItemArray items;
    for (long r : sel) items.Add(impl_->model->GetItem(static_cast<unsigned>(r)));
    impl_->view->SetSelections(items);
}

void TableView::setVisibleColumns(const std::vector<int>& columns) {
    // Columns were appended in logical order, so view column i shows model column i.
    for (unsigned i = 0; i < impl_->view->GetColumnCount(); ++i) {
        bool show = std::find(columns.begin(), columns.end(), static_cast<int>(i)) != columns.end();
        impl_->view->GetColumn(i)->SetHidden(!show);
    }
}

std::vector<long> TableView::selectedRows() const {
    std::vector<long> v;
    wxDataViewItemArray items;
    impl_->view->GetSelections(items);
    for (const auto& it : items) v.push_back(static_cast<long>(impl_->model->GetRow(it)));
    std::sort(v.begin(), v.end());
    return v;
}

void TableView::selectRows(const std::vector<long>& rows) {
    impl_->view->UnselectAll();
    if (rows.empty()) return;
    wxDataViewItemArray items;
    for (long r : rows) items.Add(impl_->model->GetItem(static_cast<unsigned>(r)));
    impl_->view->SetCurrentItem(items.front());
    impl_->view->SetSelections(items);
    impl_->view->EnsureVisible(items.front());
}

#endif

void TableView::selectRow(long row) {
    if (row >= 0 && row < rows_) selectRows({row});
}

long TableView::selectedRow() const {
    auto v = selectedRows();
    return v.empty() ? -1 : v.front();
}
