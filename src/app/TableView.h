// A virtual, text-only table that uses the platform's *native* (and therefore accessible)
// list control:
//   - Windows: wxListCtrl in virtual report mode (Win32 ListView).
//   - macOS / GTK: wxDataViewCtrl with a virtual list model (NSTableView / GtkTreeView).
// (wxListCtrl is custom drawn on macOS / GTK and wxDataViewCtrl is custom drawn on Windows;
// custom-drawn lists are invisible to screen readers.)
#pragma once

#include <wx/panel.h>

#include <functional>
#include <utility>
#include <vector>

class TableView : public wxPanel {
public:
    using TextFn = std::function<wxString(long row, int col)>;
    struct Column {
        wxString title;
        int width;  // in DIPs
    };

    TableView(wxWindow* parent, const std::vector<Column>& columns, bool multiSelect, TextFn text,
              const wxString& accessibleName, const wxString& accessibleDescription = {});
    ~TableView() override;

    void setRowCount(long rows);
    long rowCount() const { return rows_; }
    void refreshRow(long row);
    void refreshAll();
    // Show only these columns (logical indices, in this order). TextFn still receives the
    // logical column index.
    void setVisibleColumns(const std::vector<int>& columns);

    long selectedRow() const;  // first selected row or -1
    std::vector<long> selectedRows() const;
    void selectRow(long row);
    wxWindow* control() const { return ctrl_; }

    // Notifications
    std::function<void()> onSelectionChanged;
    std::function<void()> onActivated;               // Enter / double-click
    std::function<bool(const wxKeyEvent&)> onKey;    // return true if handled

private:
    struct Impl;
    Impl* impl_ = nullptr;
    wxWindow* ctrl_ = nullptr;
    long rows_ = 0;
    TextFn text_;
};
