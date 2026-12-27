/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOPlayWindow.h"

#include <algorithm>

#include <wx/app.h>
#include <wx/display.h>
#include <wx/intl.h>

#include "gui/GOGuiOrgan.h"
#include "gui/size/GOSizeKeeper.h"
#include "gui/wxcontrols/go_gui_utils.h"

#include "GOOrganController.h"
#include "GOPlayCanvas.h"
#include "go_ids.h"

static const wxSize DEFAULT_CLIENT_SIZE(1280, 860);
static const wxSize MIN_CLIENT_SIZE(760, 480);

GOPlayWindow::GOPlayWindow(
  GOGuiOrgan &guiOrgan,
  GOOrganController &organ,
  GOMidiSystem &midiSystem,
  GOSizeKeeper &sizeKeeper)
  : wxFrame(
    nullptr, wxID_ANY, wxString::Format(_("Play - %s"), organ.GetOrganName())),
    GODocumentView(&guiOrgan, this),
    r_GuiOrgan(guiOrgan),
    r_SizeKeeper(sizeKeeper),
    p_canvas(new GOPlayCanvas(this, guiOrgan, organ, midiSystem)) {
  SetIcon(get_go_icon());
  SetMinClientSize(FromDIP(MIN_CLIENT_SIZE));

  if (r_SizeKeeper.GetWindowRect().IsEmpty()) {
    // Opened for the first time
    const int displayN = wxDisplay::GetFromPoint(wxGetMousePosition());
    const wxRect displayRect
      = wxDisplay(displayN == wxNOT_FOUND ? 0 : displayN).GetClientArea();

    SetClientSize(FromDIP(DEFAULT_CLIENT_SIZE));
    SetSize(wxSize(
      std::min(GetSize().GetWidth(), displayRect.GetWidth()),
      std::min(GetSize().GetHeight(), displayRect.GetHeight())));
    SetPosition(
      displayRect.GetPosition() + (displayRect.GetSize() - GetSize()) / 2);
  } else
    r_SizeKeeper.ApplySizeInfo(*this);

  Bind(wxEVT_CHAR_HOOK, &GOPlayWindow::OnCharHook, this);
  Bind(wxEVT_CLOSE_WINDOW, &GOPlayWindow::OnClose, this);
  p_canvas->SetFocus();
}

void GOPlayWindow::OnCharHook(wxKeyEvent &event) {
  wxWindow *const pMainWindow = wxTheApp->GetTopWindow();
  bool isProcessed = false;

  if (pMainWindow && pMainWindow != this) {
    // See the comment in GOGUIPanelView::OnCharHook()
    wxKeyEvent copiedEvent(event);

    copiedEvent.SetEventObject(pMainWindow);
    isProcessed = pMainWindow->ProcessWindowEvent(copiedEvent);
  }
  if (!isProcessed)
    event.Skip();
}

void GOPlayWindow::OnClose(wxCloseEvent &event) {
  if (event.CanVeto() && r_GuiOrgan.IsPlayScreenOnly()) {
    // The main window asks for saving the changes and closes this window
    wxCommandEvent exitEvent(wxEVT_MENU, ID_FILE_EXIT);

    event.Veto();
    wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(exitEvent);
  } else {
    SyncState();
    event.Skip();
  }
}

void GOPlayWindow::SyncState() { r_SizeKeeper.CaptureSizeInfo(*this); }

void GOPlayWindow::RemoveView() {
  // The frame is destroyed later, when the organ does not exist any more
  p_canvas->Detach();
  GODocumentView::RemoveView();
}
