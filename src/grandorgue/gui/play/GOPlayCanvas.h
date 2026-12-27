/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOPLAYCANVAS_H
#define GOPLAYCANVAS_H

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <wx/font.h>
#include <wx/scrolwin.h>
#include <wx/timer.h>

#include "control/GOControlChangedHandler.h"

#include "GOPlayModel.h"

class wxGraphicsContext;

class GOButtonControl;
class GOGuiOrgan;
class GOMidiObject;
class GOMidiSystem;
class GOOrganController;

/**
 * The contents of the Play screen. It draws everything itself: the sound
 * status, the stops of all the manuals, the keyboard of one manual and the
 * combinations. The layout adapts to the window size: the elements are scaled
 * to fit, and a scroll bar appears only if the smallest scale is not enough.
 */
class GOPlayCanvas : public wxScrolledCanvas, private GOControlChangedHandler {
private:
  /** A rectangle on the screen that shows something and may be clicked */
  struct Item {
    enum class Type {
      MIDI_DEVICE,
      AUDIO_DEVICE,
      VOLUME,
      OTHER_WINDOWS,
      SETTINGS,
      PANIC,
      STATUS,
      FIX,
      PIPES,
      DIVISION_TITLE,
      DIVISION_CLEAR,
      STOP,
      LINK,
      SWELL,
      MANUAL_TAB,
      PLAYED_BY,
      CONNECT_KEYBOARD,
      KEY,
      PRESETS_LABEL,
      PRESET,
      MEMORIES_LABEL,
      MEMORY,
      SAVE,
      TRANSPOSE_LABEL,
      TRANSPOSE_DOWN,
      TRANSPOSE_VALUE,
      TRANSPOSE_UP
    };

    Type m_type;
    wxRect m_rect;
    unsigned m_DivisionI = 0;
    /** The index in the division, the combination index or the MIDI note */
    unsigned m_index = 0;
  };

  using ItemType = Item::Type;

  /** How an element that is on or off looks like */
  struct ToggleColours;

  GOGuiOrgan &r_GuiOrgan;
  GOMidiSystem &r_MidiSystem;

  /** nullptr after Detach() */
  GOOrganController *p_organ;
  /** Empty after Detach() */
  std::optional<GOPlayModel> m_model;

  /** The index of the division whose keyboard is shown */
  unsigned m_ViewedDivisionI = 0;
  GOPlayModel::Status m_status;
  bool m_HasActiveMidiDevice = false;
  wxString m_MidiDeviceText;
  wxString m_AudioDeviceText;
  wxString m_PlayedByText;
  /** The text of the button that hides or shows the other windows */
  wxString m_OtherWindowsText;

  double m_scale = 1;
  wxRect m_HeaderRect;
  wxRect m_BandRect;
  wxRect m_FooterRect;
  std::vector<Item> m_items;
  /** The item under the mouse, or -1 */
  int m_HoveredItemI = -1;
  /** The slider that follows the mouse, or -1 */
  int m_DraggedItemI = -1;

  /** The fonts by the pixel size and by whether they are bold */
  std::map<std::pair<int, bool>, wxFont> m_fonts;

  wxTimer m_RefreshTimer;

  /*
   * layout
   */

  /** @return a size of the design scaled to the current window */
  int Scale(double size) const;
  const wxFont &GetScaledFont(double size, bool isBold);
  int GetTextWidth(const wxString &text, double fontSize, bool isBold);
  Item &AddItem(
    ItemType type,
    const wxRect &rect,
    unsigned divisionI = 0,
    unsigned index = 0);

  /** Lays out the title bar with the devices and the volume */
  void LayoutHeader(int width);
  /** Lays out the sound status and the pipes at the given top position */
  void LayoutBand(int width, int y);
  /**
   * Lays out the stops of all the divisions
   * @param width the width of the window
   * @param y the top position
   * @return the bottom position
   */
  int LayoutDivisions(int width, int y);
  /**
   * Lays out the manual tabs and the keyboard
   * @param width the width of the window
   * @param y the top position
   * @param keyHeight the height of the white keys
   * @return the bottom position
   */
  int LayoutKeyboard(int width, int y, int keyHeight);
  /**
   * Lays out the combination buttons and the transposition
   * @param width the width of the window
   * @param y the top position
   * @return the bottom position
   */
  int LayoutFooter(int width, int y);
  /**
   * Lays out the whole screen with the current m_scale
   * @param size the size of the window
   * @return the used height. It may exceed the height of the window
   */
  int LayoutAll(const wxSize &size);
  /** Chooses the best scale for the window size and lays out the screen */
  void UpdateLayout();

  /*
   * drawing
   */

  /** Draws a text in one line. If it is too long, it ends with an ellipsis
   * @param alignment a combination of wxALIGN_XXX inside the rect
   */
  void DrawTextLine(
    wxGraphicsContext &gc,
    const wxString &text,
    const wxRect &rect,
    double fontSize,
    bool isBold,
    const wxColour &colour,
    int alignment = 0);
  /** Draws a text in up to two lines at the top left corner of the rect */
  void DrawWrappedText(
    wxGraphicsContext &gc,
    const wxString &text,
    const wxRect &rect,
    double fontSize,
    bool isBold,
    const wxColour &colour);
  void DrawButton(
    wxGraphicsContext &gc,
    const Item &item,
    const wxString &text,
    double fontSize,
    const ToggleColours &colours,
    double radius);
  /** Draws a slider in the rect. The position is from 0 to 1 */
  void DrawSlider(wxGraphicsContext &gc, const wxRect &rect, double position);
  void DrawStatus(wxGraphicsContext &gc, const Item &item);
  void DrawPipes(wxGraphicsContext &gc, const Item &item);
  void DrawDivisionTitle(wxGraphicsContext &gc, const Item &item);
  void DrawStop(wxGraphicsContext &gc, const Item &item);
  void DrawSwell(wxGraphicsContext &gc, const Item &item);
  void DrawKey(wxGraphicsContext &gc, const Item &item);
  void DrawCombination(wxGraphicsContext &gc, const Item &item);
  void DrawItem(wxGraphicsContext &gc, const Item &item, bool isHovered);

  /*
   * state
   */

  const GOPlayModel::Division &GetDivision(unsigned divisionI) const;
  const GOPlayModel::Division &GetViewedDivision() const;
  /** @return whether the next pressed combination button stores the stops */
  bool IsSaving() const;
  /** @return the button of the organ (preset) or of the setter (memory) */
  GOButtonControl *GetCombinationButton(const Item &item) const;
  /** @return the horizontal bar of a slider item */
  wxRect GetSliderRect(const Item &item) const;
  wxString GetToolTipText(const Item &item) const;

  /** Reads the texts of the header and of the keyboard: the names and the state
   * of the MIDI and audio devices, and whether the other windows are hidden
   * @return whether something has been changed
   */
  bool UpdateTexts();
  /** Calculates the sound status and redraws it if it has been changed */
  void UpdateStatus();
  void SetViewedDivision(unsigned divisionI);

  /*
   * actions
   */

  /** Sends a menu command to the main window */
  void SendCommand(int commandId, const wxString &argument = wxEmptyString);
  /** Opens the program settings on the page */
  void OpenSettings(const wxString &pageName);
  void ApplyFix();
  void PushCombination(const Item &item);
  /** Sets the slider according to the horizontal mouse position */
  void MoveSlider(const Item &item, int x);
  /** Changes the slider by several steps */
  void ScrollSlider(const Item &item, int nSteps);
  void ActivateItem(const Item &item);
  /** @return the object with the MIDI settings that the item shows, or
   *   nullptr */
  GOMidiObject *FindMidiObject(const Item &item) const;

  /*
   * events
   */

  /** @return the area that the item may paint: its rectangle with the shadow
   *   and the smoothed borders */
  wxRect GetPaintedRect(const Item &item) const;
  /** @return the index of the item at a point of the window, or -1 */
  int FindItemAt(const wxPoint &pos) const;
  void RefreshItem(const Item &item);
  /** Redraws all the items of the given type */
  void RefreshItems(ItemType type);
  void SetHoveredItem(int itemI);

  void ControlChanged(GOControl *pControl) override;

  void OnPaint(wxPaintEvent &event);
  void OnSize(wxSizeEvent &event);
  void OnRefreshTimer(wxTimerEvent &event);
  void OnLeftDown(wxMouseEvent &event);
  void OnLeftUp(wxMouseEvent &event);
  void OnRightDown(wxMouseEvent &event);
  void OnMotion(wxMouseEvent &event);
  void OnLeave(wxMouseEvent &event);
  void OnWheel(wxMouseEvent &event);
  void OnCaptureLost(wxMouseCaptureLostEvent &event);
  void OnKeyDown(wxKeyEvent &event);
  void OnKeyUp(wxKeyEvent &event);

public:
  /**
   * @param parent the parent window
   * @param guiOrgan the loaded organ. It opens the MIDI settings dialogs
   * @param organ the controller of the loaded organ
   * @param midiSystem the source of the MIDI device names
   */
  GOPlayCanvas(
    wxWindow *parent,
    GOGuiOrgan &guiOrgan,
    GOOrganController &organ,
    GOMidiSystem &midiSystem);
  ~GOPlayCanvas();

  /**
   * Stops using the organ. It must be called before the organ is closed if
   * the canvas may outlive the organ. Idempotent
   */
  void Detach();
};

#endif /* GOPLAYCANVAS_H */
