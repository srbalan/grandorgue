/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOPlayCanvas.h"

#include <algorithm>
#include <cmath>

#include <wx/app.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/intl.h>
#include <wx/settings.h>

#include "combinations/GOSetter.h"
#include "combinations/control/GOGeneralButtonControl.h"
#include "config/GOConfig.h"
#include "control/GOLabelControl.h"
#include "gui/GOGuiOrgan.h"
#include "gui/dialogs/settings/GOSettingsDialog.h"
#include "midi/GOMidiSystem.h"
#include "midi/ports/GOMidiPort.h"
#include "model/GODrawstop.h"
#include "model/GOEnclosure.h"
#include "model/GOManual.h"

#include "GOKeyConvert.h"
#include "GOOrganController.h"
#include "go_ids.h"

/*
 * All the sizes below are in pixels of the design. They are multiplied by
 * m_scale
 */

static constexpr double MIN_SCALE = 0.65;
static constexpr double MAX_SCALE = 1.6;
static constexpr double SCALE_STEP = 0.05;
/** The width, that is enough for the header at the scale 1 */
static constexpr double MIN_DESIGN_WIDTH = 1000;

static constexpr int PADDING = 28;
static constexpr int GAP = 8;
static constexpr int DIVISION_GAP = 28;
static constexpr int BUTTON_HEIGHT = 44;
static constexpr int HEADER_HEIGHT = 64;
static constexpr int BAND_HEIGHT = 164;
static constexpr int BAND_TEXT_WIDTH = 440;
static constexpr int TILE_MIN_WIDTH = 104;
static constexpr int TILE_HEIGHT = 82;
static constexpr int MIN_TILE_COLUMNS = 2;
static constexpr int LINK_MIN_WIDTH = 176;
static constexpr int LINK_HEIGHT = 44;
static constexpr int KEY_HEIGHT = 150;
static constexpr int KEY_MAX_HEIGHT = 210;
static constexpr int KEY_MAX_WIDTH = 46;
static constexpr int SCROLL_STEP = 20;

/** The height of a text line relative to the size of the font */
static constexpr double LINE_SPACING = 1.25;
// The size of the font that is measured for calculating the font sizes
static constexpr int FONT_PROBE_SIZE = 100;
static constexpr double TEXT_SIZE = 17;
static constexpr double SMALL_TEXT_SIZE = 13;
static constexpr double TITLE_SIZE = 23;
static constexpr double PITCH_SIZE = 22;
static constexpr double HEADLINE_SIZE = 34;

/** How many combinations of the organ are shown. The others are available on
 * the panels of the organ */
static constexpr unsigned MAX_PRESETS = 20;
static constexpr unsigned N_MEMORIES = 10;

static constexpr unsigned NOTES_IN_OCTAVE = 12;
/** The gain to turn the volume up to if the program settings are silent too */
static constexpr int FALLBACK_GAIN_DB = -15;
static constexpr int KEY_PRESS_VELOCITY = 0x7f;
static constexpr int MAX_ENCLOSURE_VALUE = 127;
static constexpr int REFRESH_INTERVAL_MS = 500;
static constexpr int ENCLOSURE_WHEEL_STEP = 4;

static const wxColour COLOUR_GROUND(0x2a, 0x1a, 0x24);
static const wxColour COLOUR_PANEL(0x38, 0x23, 0x2f);
static const wxColour COLOUR_BAR(0x1e, 0x12, 0x19);
static const wxColour COLOUR_BAND_TOP(0x4a, 0x2c, 0x3b);
static const wxColour COLOUR_BORDER(0x7d, 0x5f, 0x70);
static const wxColour COLOUR_HOVER_BORDER(0xb8, 0x9c, 0xab);
static const wxColour COLOUR_TEXT(0xf7, 0xf0, 0xea);
static const wxColour COLOUR_SECONDARY_TEXT(0xdc, 0xcb, 0xd4);
static const wxColour COLOUR_IVORY(0xf6, 0xf0, 0xe6);
static const wxColour COLOUR_IVORY_SHADOW(0xb3, 0xa4, 0x93);
static const wxColour COLOUR_INK(0x24, 0x15, 0x1d);
static const wxColour COLOUR_ACCENT(0xff, 0x9f, 0x8a);
static const wxColour COLOUR_ACCENT_TEXT(0xff, 0xb3, 0xa1);
static const wxColour COLOUR_REED_INK(0xa3, 0x20, 0x1d);
static const wxColour COLOUR_PIPE_LEFT(0x8d, 0x9d, 0xa8);
static const wxColour COLOUR_PIPE_LIGHT(0xd5, 0xdf, 0xe4);
static const wxColour COLOUR_PIPE_RIGHT(0x76, 0x86, 0x8f);
static const wxColour COLOUR_LIT_PIPE_LIGHT(0xff, 0xf4, 0xec);

static const wxString WX_ELLIPSIS = wxString::FromUTF8("\u2026");
static const wxString WX_MINUS = wxString::FromUTF8("\u2212");

struct GOPlayCanvas::ToggleColours {
  wxColour m_fill;
  wxColour m_text;
  wxColour m_border;
  bool m_IsBorderDashed = false;
  bool m_HasShadow = false;
};

static bool is_black_key(unsigned midiNote) {
  const unsigned noteInOctave = midiNote % NOTES_IN_OCTAVE;

  return noteInOctave == 1 || noteInOctave == 3 || noteInOctave == 6
    || noteInOctave == 8 || noteInOctave == 10;
}

static wxString get_memory_button_name(unsigned memoryI) {
  return wxString::Format(wxT("General%02u"), memoryI + 1);
}

/*
 * constructor / destructor
 */

GOPlayCanvas::GOPlayCanvas(
  wxWindow *parent,
  GOGuiOrgan &guiOrgan,
  GOOrganController &organ,
  GOMidiSystem &midiSystem)
  : wxScrolledCanvas(
    parent,
    wxID_ANY,
    wxDefaultPosition,
    wxDefaultSize,
    wxVSCROLL | wxWANTS_CHARS),
    r_GuiOrgan(guiOrgan),
    r_MidiSystem(midiSystem),
    p_organ(&organ),
    m_model(organ),
    m_RefreshTimer(this) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);

  // Start with the first real manual: a pedalboard is rarely the first thing
  // to play
  const auto &divisions = m_model->GetDivisions();

  if (
    divisions.size() > 1 && organ.GetFirstManualIndex() == 0
    && divisions[1].p_manual)
    m_ViewedDivisionI = 1;

  Bind(wxEVT_PAINT, &GOPlayCanvas::OnPaint, this);
  Bind(wxEVT_SIZE, &GOPlayCanvas::OnSize, this);
  Bind(wxEVT_TIMER, &GOPlayCanvas::OnRefreshTimer, this);
  Bind(wxEVT_LEFT_DOWN, &GOPlayCanvas::OnLeftDown, this);
  // Otherwise every second one of the quick clicks would be lost
  Bind(wxEVT_LEFT_DCLICK, &GOPlayCanvas::OnLeftDown, this);
  Bind(wxEVT_LEFT_UP, &GOPlayCanvas::OnLeftUp, this);
  Bind(wxEVT_RIGHT_DOWN, &GOPlayCanvas::OnRightDown, this);
  Bind(wxEVT_MOTION, &GOPlayCanvas::OnMotion, this);
  Bind(wxEVT_LEAVE_WINDOW, &GOPlayCanvas::OnLeave, this);
  Bind(wxEVT_MOUSEWHEEL, &GOPlayCanvas::OnWheel, this);
  Bind(wxEVT_MOUSE_CAPTURE_LOST, &GOPlayCanvas::OnCaptureLost, this);
  Bind(wxEVT_KEY_DOWN, &GOPlayCanvas::OnKeyDown, this);
  Bind(wxEVT_KEY_UP, &GOPlayCanvas::OnKeyUp, this);

  organ.RegisterControlChangedHandler(this);
  UpdateTexts();
  UpdateStatus();
  m_RefreshTimer.Start(REFRESH_INTERVAL_MS);
}

GOPlayCanvas::~GOPlayCanvas() {
  if (HasCapture())
    ReleaseMouse();
  Detach();
}

void GOPlayCanvas::Detach() {
  if (p_organ) {
    m_RefreshTimer.Stop();
    p_organ->UnRegisterControlChangedHandler(this);
    m_items.clear();
    m_HoveredItemI = -1;
    m_DraggedItemI = -1;
    m_model.reset();
    p_organ = nullptr;
  }
}

/*
 * layout
 */

int GOPlayCanvas::Scale(double size) const {
  return (int)std::lround(size * m_scale);
}

const wxFont &GOPlayCanvas::GetScaledFont(double size, bool isBold) {
  const std::pair<int, bool> key(std::max(Scale(size), 1), isBold);
  auto iter = m_fonts.find(key);

  if (iter == m_fonts.end()) {
    wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);

    int width = 0;
    int height = 0;

    font.SetWeight(isBold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
    font.SetPixelSize(wxSize(0, FONT_PROBE_SIZE));
    // The platforms understand the pixel size differently: with or without the
    // line spacing. So correct it by the real height of the line. A large size
    // is measured because the height is a whole number of pixels
    GetTextExtent(wxT("Hg"), &width, &height, nullptr, nullptr, &font);
    if (height > 0)
      font.SetPixelSize(wxSize(
        0,
        std::max(
          (int)std::lround(key.first * LINE_SPACING * FONT_PROBE_SIZE / height),
          1)));
    iter = m_fonts.emplace(key, font).first;
  }
  return iter->second;
}

int GOPlayCanvas::GetTextWidth(
  const wxString &text, double fontSize, bool isBold) {
  int width = 0;
  int height = 0;

  GetTextExtent(
    text, &width, &height, nullptr, nullptr, &GetScaledFont(fontSize, isBold));
  return width;
}

GOPlayCanvas::Item &GOPlayCanvas::AddItem(
  ItemType type, const wxRect &rect, unsigned divisionI, unsigned index) {
  m_items.push_back({type, rect, divisionI, index});
  return m_items.back();
}

void GOPlayCanvas::LayoutHeader(int width) {
  const int height = Scale(HEADER_HEIGHT);
  const int buttonHeight = Scale(BUTTON_HEIGHT);
  const int y = (height - buttonHeight) / 2;
  int x = width - Scale(PADDING);

  // From the right to the left
  auto addButton = [&](ItemType type, int buttonWidth) {
    x -= buttonWidth;
    AddItem(type, wxRect(x, y, buttonWidth, buttonHeight));
    x -= Scale(14);
  };
  auto getDeviceWidth = [&](const wxString &text) {
    return std::min(
      GetTextWidth(text, TEXT_SIZE, false) + Scale(38), Scale(230));
  };

  m_HeaderRect = wxRect(0, 0, width, height);
  addButton(
    ItemType::PANIC,
    GetTextWidth(_("Stop all sound"), TEXT_SIZE, true) + Scale(36));
  addButton(
    ItemType::SETTINGS,
    GetTextWidth(_("Settings"), TEXT_SIZE, false) + Scale(16));
  addButton(
    ItemType::OTHER_WINDOWS,
    GetTextWidth(m_OtherWindowsText, TEXT_SIZE, false) + Scale(16));
  addButton(
    ItemType::VOLUME, GetTextWidth(_("Volume"), TEXT_SIZE, false) + Scale(210));
  addButton(ItemType::AUDIO_DEVICE, getDeviceWidth(m_AudioDeviceText));
  addButton(ItemType::MIDI_DEVICE, getDeviceWidth(m_MidiDeviceText));
  // The rest is for the name of the organ
  m_HeaderRect.SetWidth(width);
}

void GOPlayCanvas::LayoutBand(int width, int y) {
  const int padding = Scale(PADDING);
  const int height = Scale(BAND_HEIGHT);
  const int textWidth = std::min(Scale(BAND_TEXT_WIDTH), width / 2);

  m_BandRect = wxRect(0, y, width, height);
  AddItem(ItemType::STATUS, wxRect(padding, y, textWidth, height));
  if (m_status.m_fix != GOPlayModel::Status::Fix::NONE) {
    const int buttonWidth = std::min(
      GetTextWidth(m_status.m_FixLabel, TEXT_SIZE, true) + Scale(36),
      textWidth);

    AddItem(
      ItemType::FIX,
      wxRect(
        padding,
        y + height - Scale(BUTTON_HEIGHT + 16),
        buttonWidth,
        Scale(BUTTON_HEIGHT)));
  }

  const int pipesX = 2 * padding + textWidth;

  AddItem(
    ItemType::PIPES,
    wxRect(
      pipesX, y + Scale(12), width - padding - pipesX, height - Scale(12)));
}

int GOPlayCanvas::LayoutDivisions(int width, int y) {
  const auto &divisions = m_model->GetDivisions();
  const unsigned nDivisions = divisions.size();
  const int gap = Scale(GAP);
  const int divisionGap = Scale(DIVISION_GAP);
  const int availableWidth
    = width - 2 * Scale(PADDING) - divisionGap * ((int)nDivisions - 1);
  std::vector<int> nColumns(nDivisions);
  int nAllColumns = 0;
  int nRows = 0;
  int nMaxTiles = 1;

  // Several swells show their names, so they need more place than one swell
  auto getSwellColumns = [&divisions](unsigned divisionI) {
    return divisions[divisionI].mp_swells.size() > 1 ? MIN_TILE_COLUMNS : 1;
  };
  auto getTileCount = [&](unsigned divisionI) {
    return (int)divisions[divisionI].m_stops.size()
      + (int)divisions[divisionI].mp_swells.size() * getSwellColumns(divisionI);
  };
  // The width of the tiles if they stand with this number of columns
  auto getTileWidth = [&](int nTileColumns) {
    return (availableWidth - gap * (nTileColumns - (int)nDivisions))
      / std::max(nTileColumns, 1);
  };

  for (unsigned divisionI = 0; divisionI < nDivisions; divisionI++)
    nMaxTiles = std::max(nMaxTiles, getTileCount(divisionI));

  // Find the least number of rows that keeps the tiles wide enough
  do {
    nRows++;
    nAllColumns = 0;
    for (unsigned divisionI = 0; divisionI < nDivisions; divisionI++) {
      nColumns[divisionI] = std::max(
        MIN_TILE_COLUMNS, (getTileCount(divisionI) + nRows - 1) / nRows);
      nAllColumns += nColumns[divisionI];
    }
  } while (nRows < nMaxTiles
           && getTileWidth(nAllColumns) < Scale(TILE_MIN_WIDTH));

  const int tileWidth = getTileWidth(nAllColumns);
  const int tileHeight = Scale(TILE_HEIGHT);
  const int titleHeight = Scale(BUTTON_HEIGHT);
  const int linkHeight = Scale(LINK_HEIGHT);
  int x = Scale(PADDING);
  int bottom = y;

  for (unsigned divisionI = 0; divisionI < nDivisions; divisionI++) {
    const GOPlayModel::Division &division = divisions[divisionI];
    const int nDivisionColumns = nColumns[divisionI];
    const int divisionWidth
      = nDivisionColumns * tileWidth + (nDivisionColumns - 1) * gap;
    const int clearWidth
      = GetTextWidth(_("Clear"), TEXT_SIZE, false) + Scale(16);
    int divisionY = y + titleHeight + Scale(6);

    AddItem(
      ItemType::DIVISION_TITLE,
      wxRect(x, y, divisionWidth - clearWidth - gap, titleHeight),
      divisionI);
    if (!division.m_stops.empty() || !division.m_links.empty())
      AddItem(
        ItemType::DIVISION_CLEAR,
        wxRect(x + divisionWidth - clearWidth, y, clearWidth, titleHeight),
        divisionI);

    // The stops and then the swells in one grid
    const int nStops = division.m_stops.size();
    const int nSwells = division.mp_swells.size();
    const int nSwellColumns = getSwellColumns(divisionI);
    int tileI = 0;

    auto addTile = [&](ItemType type, int index, int nTileColumns) {
      // Do not break a wide tile between two rows
      if (tileI % nDivisionColumns + nTileColumns > nDivisionColumns)
        tileI += nDivisionColumns - tileI % nDivisionColumns;
      AddItem(
        type,
        wxRect(
          x + (tileI % nDivisionColumns) * (tileWidth + gap),
          divisionY + (tileI / nDivisionColumns) * (tileHeight + gap),
          nTileColumns * tileWidth + (nTileColumns - 1) * gap,
          tileHeight),
        divisionI,
        index);
      tileI += nTileColumns;
    };

    for (int stopI = 0; stopI < nStops; stopI++)
      addTile(ItemType::STOP, stopI, 1);
    for (int swellI = 0; swellI < nSwells; swellI++)
      addTile(ItemType::SWELL, swellI, nSwellColumns);
    divisionY += ((tileI + nDivisionColumns - 1) / nDivisionColumns)
      * (tileHeight + gap);

    const int nLinks = division.m_links.size();
    const int nLinksPerRow = std::clamp(
      (divisionWidth + gap) / (Scale(LINK_MIN_WIDTH) + gap),
      1,
      std::max(nLinks, 1));
    const int linkWidth
      = (divisionWidth - (nLinksPerRow - 1) * gap) / nLinksPerRow;

    if (nLinks) {
      // The shadow of the tiles needs some place
      divisionY += Scale(4);
      for (int linkI = 0; linkI < nLinks; linkI++)
        AddItem(
          ItemType::LINK,
          wxRect(
            x + (linkI % nLinksPerRow) * (linkWidth + gap),
            divisionY + (linkI / nLinksPerRow) * (linkHeight + gap),
            linkWidth,
            linkHeight),
          divisionI,
          linkI);
      divisionY
        += ((nLinks + nLinksPerRow - 1) / nLinksPerRow) * (linkHeight + gap);
    }
    bottom = std::max(bottom, divisionY - gap);
    x += divisionWidth + divisionGap;
  }
  return bottom;
}

int GOPlayCanvas::LayoutKeyboard(int width, int y, int keyHeight) {
  const auto &divisions = m_model->GetDivisions();
  const int left = Scale(PADDING);
  const int right = width - left;
  const int tabHeight = Scale(BUTTON_HEIGHT);
  int x = left;

  // The tabs stand in the order of the real manuals: from the top one
  for (unsigned divisionI = divisions.size(); divisionI-- > 0;)
    if (divisions[divisionI].p_manual) {
      const int tabWidth
        = GetTextWidth(divisions[divisionI].m_name, TEXT_SIZE, true)
        + Scale(32);

      AddItem(
        ItemType::MANUAL_TAB, wxRect(x, y, tabWidth, tabHeight), divisionI);
      x += tabWidth + Scale(GAP);
    }

  const int connectWidth
    = GetTextWidth(_("Set up keyboard"), TEXT_SIZE, false) + Scale(16);
  const int playedByWidth = std::min(
    GetTextWidth(m_PlayedByText, TEXT_SIZE, false) + Scale(12),
    std::max(right - x - connectWidth - Scale(GAP), 0));

  x += Scale(GAP);
  AddItem(ItemType::PLAYED_BY, wxRect(x, y, playedByWidth, tabHeight));
  AddItem(
    ItemType::CONNECT_KEYBOARD,
    wxRect(x + playedByWidth, y, connectWidth, tabHeight),
    m_ViewedDivisionI);
  y += tabHeight + Scale(10);

  GOManual &manual = *GetViewedDivision().p_manual;
  const unsigned firstNote = manual.GetFirstAccessibleKeyMIDINoteNumber();
  const unsigned nKeys = manual.GetNumberOfAccessibleKeys();
  int nWhiteKeys = 0;

  for (unsigned keyI = 0; keyI < nKeys; keyI++)
    if (!is_black_key(firstNote + keyI))
      nWhiteKeys++;

  const double keyWidth = std::min(
    (double)(right - left) / std::max(nWhiteKeys, 1), KEY_MAX_WIDTH * m_scale);

  // The black keys go after all the white ones, because they lie over them
  for (bool isBlack : {false, true}) {
    int whiteKeyI = 0;

    for (unsigned keyI = 0; keyI < nKeys; keyI++) {
      const unsigned midiNote = firstNote + keyI;
      const bool isBlackKey = is_black_key(midiNote);

      if (isBlackKey == isBlack) {
        const double keyX = whiteKeyI - (isBlack ? 0.3 : 0.0);
        const int keyLeft = left + (int)std::lround(keyX * keyWidth);
        const int keyRight
          = left + (int)std::lround((keyX + (isBlack ? 0.6 : 1.0)) * keyWidth);

        AddItem(
          ItemType::KEY,
          wxRect(
            keyLeft,
            y,
            keyRight - keyLeft,
            isBlack ? keyHeight * 5 / 8 : keyHeight),
          m_ViewedDivisionI,
          midiNote);
      }
      if (!isBlackKey)
        whiteKeyI++;
    }
  }
  return y + keyHeight;
}

int GOPlayCanvas::LayoutFooter(int width, int y) {
  const int buttonSize = Scale(BUTTON_HEIGHT);
  const int gap = Scale(5);
  const int left = Scale(PADDING);
  const int right = width - left;
  const int top = y;
  int x = left;

  y += Scale(14);

  // Begins a new row if there is no place for the group in the current one
  auto beginGroup = [&](int groupWidth) {
    if (x > left && x + groupWidth > right) {
      x = left;
      y += buttonSize + Scale(10);
    }
  };
  auto addElement = [&](ItemType type, int elementWidth, unsigned index) {
    AddItem(type, wxRect(x, y, elementWidth, buttonSize), 0, index);
    x += elementWidth + gap;
  };

  const unsigned nPresets = std::min(p_organ->GetGeneralCount(), MAX_PRESETS);

  if (nPresets) {
    const int labelWidth
      = GetTextWidth(_("Presets"), TEXT_SIZE, false) + Scale(4);

    beginGroup(labelWidth + (int)nPresets * (buttonSize + gap));
    addElement(ItemType::PRESETS_LABEL, labelWidth, 0);
    for (unsigned presetI = 0; presetI < nPresets; presetI++) {
      if (x + buttonSize > right)
        beginGroup(right);
      addElement(ItemType::PRESET, buttonSize, presetI);
    }
    x += Scale(12);
  }

  const int memoriesLabelWidth
    = std::max(
        GetTextWidth(_("My combinations"), TEXT_SIZE, false),
        GetTextWidth(_("Pick a slot"), TEXT_SIZE, false))
    + Scale(4);
  const int saveWidth = std::max(
                          GetTextWidth(_("Save stops"), TEXT_SIZE, true),
                          GetTextWidth(_("Cancel"), TEXT_SIZE, true))
    + Scale(32);

  beginGroup(
    memoriesLabelWidth + (int)N_MEMORIES * (buttonSize + gap) + gap
    + saveWidth);
  addElement(ItemType::MEMORIES_LABEL, memoriesLabelWidth, 0);
  for (unsigned memoryI = 0; memoryI < N_MEMORIES; memoryI++)
    addElement(ItemType::MEMORY, buttonSize, memoryI);
  addElement(ItemType::SAVE, saveWidth, 0);
  x += Scale(12);

  const int transposeLabelWidth
    = GetTextWidth(_("Transpose"), TEXT_SIZE, false) + Scale(4);
  const int transposeWidth
    = transposeLabelWidth + 2 * buttonSize + Scale(40) + 3 * gap;

  beginGroup(transposeWidth);
  x = std::max(x, right - transposeWidth);
  addElement(ItemType::TRANSPOSE_LABEL, transposeLabelWidth, 0);
  addElement(ItemType::TRANSPOSE_DOWN, buttonSize, 0);
  addElement(ItemType::TRANSPOSE_VALUE, Scale(40), 0);
  addElement(ItemType::TRANSPOSE_UP, buttonSize, 0);

  y += buttonSize + Scale(14);
  m_FooterRect = wxRect(0, top, width, y - top);
  return y;
}

int GOPlayCanvas::LayoutAll(const wxSize &size) {
  const int width = size.GetWidth();
  const int minKeyHeight = Scale(KEY_HEIGHT);
  const int sectionGap = Scale(18);

  m_items.clear();
  LayoutHeader(width);
  LayoutBand(width, m_HeaderRect.GetHeight());

  const int divisionsBottom = LayoutDivisions(
    width, m_BandRect.GetY() + m_BandRect.GetHeight() + Scale(12));

  // Everything below is pressed to the bottom of the window. Find its height
  const size_t nUpperItems = m_items.size();
  const int keyboardHeight = LayoutKeyboard(width, 0, minKeyHeight);
  const int footerHeight = LayoutFooter(width, 0);

  m_items.resize(nUpperItems);

  const int usedHeight
    = divisionsBottom + sectionGap + keyboardHeight + sectionGap + footerHeight;
  const int freeHeight = std::max(size.GetHeight() - usedHeight, 0);
  const int keyHeight
    = minKeyHeight + std::min(freeHeight, Scale(KEY_MAX_HEIGHT - KEY_HEIGHT));
  const int footerY = std::max(usedHeight, size.GetHeight()) - footerHeight;

  LayoutKeyboard(
    width,
    footerY - sectionGap - (keyboardHeight - minKeyHeight + keyHeight),
    keyHeight);
  LayoutFooter(width, footerY);
  return usedHeight;
}

void GOPlayCanvas::UpdateLayout() {
  if (p_organ) {
    const wxSize size = GetClientSize();
    const double maxScale
      = std::clamp(size.GetWidth() / MIN_DESIGN_WIDTH, MIN_SCALE, MAX_SCALE);
    int height = 0;

    m_scale = maxScale;
    height = LayoutAll(size);
    while (height > size.GetHeight() && m_scale > MIN_SCALE) {
      m_scale = std::max(m_scale - SCALE_STEP, MIN_SCALE);
      height = LayoutAll(size);
    }
    m_HoveredItemI = -1;
    m_DraggedItemI = -1;
    SetScrollRate(0, SCROLL_STEP);
    SetVirtualSize(size.GetWidth(), std::max(height, size.GetHeight()));
    Refresh();
  }
}

/*
 * drawing
 */

void GOPlayCanvas::DrawTextLine(
  wxGraphicsContext &gc,
  const wxString &text,
  const wxRect &rect,
  double fontSize,
  bool isBold,
  const wxColour &colour,
  int alignment) {
  double width = 0;
  double height = 0;
  wxString shownText = text;

  gc.SetFont(GetScaledFont(fontSize, isBold), colour);
  gc.GetTextExtent(shownText, &width, &height);
  while (width > rect.GetWidth() && shownText.length() > 1) {
    shownText.Truncate(
      shownText.length() - (shownText.EndsWith(WX_ELLIPSIS) ? 2 : 1));
    shownText = shownText.Trim() + WX_ELLIPSIS;
    gc.GetTextExtent(shownText, &width, &height);
  }

  double x = rect.GetX();
  double y = rect.GetY();

  if (alignment & wxALIGN_CENTRE_HORIZONTAL)
    x += (rect.GetWidth() - width) / 2;
  else if (alignment & wxALIGN_RIGHT)
    x += rect.GetWidth() - width;
  if (alignment & wxALIGN_CENTRE_VERTICAL)
    y += (rect.GetHeight() - height) / 2;
  else if (alignment & wxALIGN_BOTTOM)
    y += rect.GetHeight() - height;
  gc.DrawText(shownText, x, y);
}

void GOPlayCanvas::DrawWrappedText(
  wxGraphicsContext &gc,
  const wxString &text,
  const wxRect &rect,
  double fontSize,
  bool isBold,
  const wxColour &colour) {
  const double maxWidth = rect.GetWidth();
  double fittingSize = fontSize;
  double lineHeight = 0;
  wxString firstLine;
  wxString secondLine;
  bool isFitting = false;

  auto getWidth = [&](const wxString &line) {
    double width = 0;

    gc.GetTextExtent(line, &width, &lineHeight);
    return width;
  };

  // Reduce the font until the text fits two lines
  while (!isFitting) {
    gc.SetFont(GetScaledFont(fittingSize, isBold), colour);
    firstLine = text;
    secondLine = wxEmptyString;
    while (getWidth(firstLine) > maxWidth && firstLine.Contains(wxT(" "))) {
      secondLine = firstLine.AfterLast(wxT(' '))
        + (secondLine.IsEmpty() ? wxT("") : wxT(" ")) + secondLine;
      firstLine = firstLine.BeforeLast(wxT(' '));
    }
    isFitting = fittingSize <= SMALL_TEXT_SIZE
      || (getWidth(firstLine) <= maxWidth && getWidth(secondLine) <= maxWidth);
    if (!isFitting)
      fittingSize -= 1;
  }

  wxRect lineRect(
    rect.GetX(), rect.GetY(), rect.GetWidth(), (int)std::ceil(lineHeight));

  DrawTextLine(gc, firstLine, lineRect, fittingSize, isBold, colour);
  if (!secondLine.IsEmpty()) {
    lineRect.Offset(0, (int)std::ceil(lineHeight * 0.92));
    DrawTextLine(gc, secondLine, lineRect, fittingSize, isBold, colour);
  }
}

static void draw_box(
  wxGraphicsContext &gc,
  const wxRect &rect,
  double radius,
  const wxColour &fill,
  const wxColour &border,
  double borderWidth,
  bool isDashed = false) {
  const double inset = borderWidth / 2;

  if (fill.IsOk())
    gc.SetBrush(wxBrush(fill));
  else
    gc.SetBrush(*wxTRANSPARENT_BRUSH);
  if (border.IsOk())
    gc.SetPen(gc.CreatePen(
      wxGraphicsPenInfo(border, borderWidth)
        .Style(isDashed ? wxPENSTYLE_SHORT_DASH : wxPENSTYLE_SOLID)));
  else
    gc.SetPen(*wxTRANSPARENT_PEN);
  gc.DrawRoundedRectangle(
    rect.GetX() + inset,
    rect.GetY() + inset,
    rect.GetWidth() - borderWidth,
    rect.GetHeight() - borderWidth,
    radius);
}

void GOPlayCanvas::DrawButton(
  wxGraphicsContext &gc,
  const Item &item,
  const wxString &text,
  double fontSize,
  const ToggleColours &colours,
  double radius) {
  const int inset = std::min(Scale(8), item.m_rect.GetWidth() / 6);
  const wxRect textRect = item.m_rect.Deflate(inset, 0);
  double fittingSize = fontSize;

  draw_box(
    gc,
    item.m_rect,
    radius,
    colours.m_fill,
    colours.m_border,
    std::max(Scale(2), 1),
    colours.m_IsBorderDashed);
  while (fittingSize > SMALL_TEXT_SIZE
         && GetTextWidth(text, fittingSize, true) > textRect.GetWidth())
    fittingSize -= 1;
  DrawTextLine(
    gc,
    text,
    textRect,
    fittingSize,
    true,
    colours.m_text,
    wxALIGN_CENTRE_HORIZONTAL | wxALIGN_CENTRE_VERTICAL);
}

void GOPlayCanvas::DrawSlider(
  wxGraphicsContext &gc, const wxRect &rect, double position) {
  const int trackHeight = std::max(Scale(6), 3);
  const int knobSize = Scale(20);
  const int trackY = rect.GetY() + (rect.GetHeight() - trackHeight) / 2;
  const int knobX
    = rect.GetX() + (int)std::lround(position * (rect.GetWidth() - knobSize));
  const wxRect track(rect.GetX(), trackY, rect.GetWidth(), trackHeight);
  const wxRect filled(
    rect.GetX(), trackY, knobX - rect.GetX() + knobSize / 2, trackHeight);

  draw_box(gc, track, trackHeight / 2.0, COLOUR_BORDER, wxNullColour, 0);
  draw_box(gc, filled, trackHeight / 2.0, COLOUR_IVORY, wxNullColour, 0);
  gc.SetBrush(wxBrush(COLOUR_IVORY));
  gc.SetPen(*wxTRANSPARENT_PEN);
  gc.DrawEllipse(
    knobX, rect.GetY() + (rect.GetHeight() - knobSize) / 2, knobSize, knobSize);
}

void GOPlayCanvas::DrawStatus(wxGraphicsContext &gc, const Item &item) {
  const bool hasFix = m_status.m_fix != GOPlayModel::Status::Fix::NONE;
  wxRect rect = item.m_rect;

  rect.Offset(0, Scale(hasFix ? 14 : 38));
  rect.SetHeight(Scale(HEADLINE_SIZE * 1.3));
  DrawTextLine(gc, m_status.m_headline, rect, HEADLINE_SIZE, true, COLOUR_TEXT);
  rect.Offset(0, Scale(HEADLINE_SIZE * 1.4));
  // Up to two lines
  rect.SetHeight(Scale(TEXT_SIZE * 2 * LINE_SPACING));
  DrawWrappedText(
    gc, m_status.m_detail, rect, TEXT_SIZE, false, COLOUR_SECONDARY_TEXT);
}

void GOPlayCanvas::DrawPipes(wxGraphicsContext &gc, const Item &item) {
  const wxRect &rect = item.m_rect;
  GOManual &manual = *GetViewedDivision().p_manual;
  const unsigned firstNote = manual.GetFirstAccessibleKeyMIDINoteNumber();
  const unsigned nKeys = manual.GetNumberOfAccessibleKeys();
  const double step = rect.GetWidth() / (double)std::max(nKeys, 1u);
  const double pipeGap = std::min(3 * m_scale, step / 4);
  const double pipeWidth = step - pipeGap;
  const double bayWidth = std::max(nKeys / 3.0, 1.0);

  gc.SetPen(*wxTRANSPARENT_PEN);
  for (unsigned keyI = 0; keyI < nKeys; keyI++) {
    // The pipes stand as in a facade: the longest ones are at the sides and in
    // the centre
    const unsigned bayI = std::min((unsigned)(keyI / bayWidth), 2u);
    const double distance
      = std::fabs((keyI + 0.5 - bayI * bayWidth) / bayWidth * 2 - 1);
    const double height = rect.GetHeight()
      * (bayI == 1 ? 0.97 - distance * 0.44 : 0.48 + distance * 0.44);
    const double x = rect.GetX() + keyI * step;
    const double y = rect.GetY() + rect.GetHeight() - height;
    const bool isLit
      = m_status.m_IsAudible && manual.IsKeyDown(firstNote + keyI);
    wxGraphicsGradientStops stops(
      isLit ? COLOUR_ACCENT_TEXT : COLOUR_PIPE_LEFT,
      isLit ? COLOUR_ACCENT : COLOUR_PIPE_RIGHT);

    stops.Add(isLit ? COLOUR_LIT_PIPE_LIGHT : COLOUR_PIPE_LIGHT, 0.38f);
    gc.SetBrush(gc.CreateLinearGradientBrush(x, y, x + pipeWidth, y, stops));
    gc.DrawRectangle(x, y, pipeWidth, height);

    // The mouth of the pipe
    gc.SetBrush(wxBrush(COLOUR_INK));
    gc.DrawEllipse(
      x + pipeWidth * 0.22,
      rect.GetY() + rect.GetHeight() - 28 * m_scale,
      pipeWidth * 0.56,
      9 * m_scale);
  }
}

void GOPlayCanvas::DrawDivisionTitle(wxGraphicsContext &gc, const Item &item) {
  const GOPlayModel::Division &division = GetDivision(item.m_DivisionI);
  const unsigned nStops = division.m_stops.size();
  const unsigned nEngaged = GOPlayModel::countEngagedStops(division);
  const int titleWidth
    = GetTextWidth(division.m_name, TITLE_SIZE, true) + Scale(12);
  wxRect rect = item.m_rect;

  DrawTextLine(
    gc,
    division.m_name,
    rect,
    TITLE_SIZE,
    true,
    COLOUR_TEXT,
    wxALIGN_CENTRE_VERTICAL);
  rect.SetX(rect.GetX() + titleWidth);
  rect.SetWidth(rect.GetWidth() - titleWidth);
  if (nStops && rect.GetWidth() > Scale(40))
    DrawTextLine(
      gc,
      nEngaged ? wxString::Format(_("%u of %u on"), nEngaged, nStops)
               : wxString(_("All off")),
      rect,
      TEXT_SIZE,
      false,
      COLOUR_SECONDARY_TEXT,
      wxALIGN_CENTRE_VERTICAL);
}

void GOPlayCanvas::DrawStop(wxGraphicsContext &gc, const Item &item) {
  const GOPlayModel::Control &control
    = GetDivision(item.m_DivisionI).m_stops[item.m_index];
  const bool isOn = control.p_drawstop->IsEngaged();
  const double radius = 6 * m_scale;
  const wxColour textColour = isOn
    ? (control.m_IsReed ? COLOUR_REED_INK : COLOUR_INK)
    : (control.m_IsReed ? COLOUR_ACCENT_TEXT : COLOUR_TEXT);

  if (isOn) {
    wxRect shadow = item.m_rect;

    shadow.Offset(0, Scale(4));
    draw_box(gc, shadow, radius, COLOUR_IVORY_SHADOW, wxNullColour, 0);
  }
  draw_box(
    gc,
    item.m_rect,
    radius,
    isOn ? COLOUR_IVORY : COLOUR_PANEL,
    isOn ? COLOUR_IVORY : COLOUR_BORDER,
    std::max(Scale(2), 1));

  const wxRect textRect = item.m_rect.Deflate(Scale(8), Scale(8));

  DrawWrappedText(gc, control.m_name, textRect, TEXT_SIZE, true, textColour);
  DrawTextLine(
    gc,
    control.m_pitch,
    textRect,
    PITCH_SIZE,
    true,
    textColour,
    wxALIGN_BOTTOM);
}

void GOPlayCanvas::DrawSwell(wxGraphicsContext &gc, const Item &item) {
  const std::vector<GOEnclosure *> &mpSwells
    = GetDivision(item.m_DivisionI).mp_swells;
  const GOEnclosure &enclosure = *mpSwells[item.m_index];
  const double position
    = enclosure.GetEnclosureValue() / (double)MAX_ENCLOSURE_VALUE;
  const wxString value
    = wxString::Format(wxT("%d%%"), (int)std::lround(position * 100));
  wxRect rect = item.m_rect.Deflate(Scale(10), Scale(8));

  draw_box(gc, item.m_rect, 6 * m_scale, COLOUR_BAR, wxNullColour, 0);
  DrawTextLine(
    gc, value, rect, TEXT_SIZE, false, COLOUR_SECONDARY_TEXT, wxALIGN_RIGHT);
  rect.SetWidth(rect.GetWidth() - GetTextWidth(value, TEXT_SIZE, false));
  DrawTextLine(
    gc,
    mpSwells.size() == 1 ? wxString(_("Swell")) : enclosure.GetName(),
    rect,
    TEXT_SIZE,
    true,
    COLOUR_TEXT);
  DrawSlider(gc, GetSliderRect(item), position);
}

void GOPlayCanvas::DrawKey(wxGraphicsContext &gc, const Item &item) {
  const bool isDown
    = GetDivision(item.m_DivisionI).p_manual->IsKeyDown(item.m_index);
  const bool isBlack = is_black_key(item.m_index);
  const double radius = 4 * m_scale;
  // The rounded top corners are hidden above the keyboard
  wxRect rect = item.m_rect;

  gc.PushState();
  gc.Clip(rect.GetX(), rect.GetY(), rect.GetWidth() + 1, rect.GetHeight() + 1);
  rect.SetY(rect.GetY() - Scale(6));
  rect.SetHeight(rect.GetHeight() + Scale(6));
  draw_box(
    gc,
    rect,
    radius,
    isDown      ? COLOUR_ACCENT
      : isBlack ? COLOUR_INK
                : COLOUR_IVORY,
    COLOUR_BAR,
    1);
  if (!isBlack && item.m_index % NOTES_IN_OCTAVE == 0) {
    rect.SetHeight(rect.GetHeight() - Scale(6));
    DrawTextLine(
      gc,
      wxString::Format(wxT("C%d"), (int)(item.m_index / NOTES_IN_OCTAVE) - 1),
      rect,
      SMALL_TEXT_SIZE,
      false,
      COLOUR_INK,
      wxALIGN_CENTRE_HORIZONTAL | wxALIGN_BOTTOM);
  }
  gc.PopState();
}

void GOPlayCanvas::DrawCombination(wxGraphicsContext &gc, const Item &item) {
  const GOButtonControl *const pButton = GetCombinationButton(item);
  const bool isMemory = item.m_type == ItemType::MEMORY;
  const bool isOn = pButton && pButton->IsEngaged();
  const bool isToSave = IsSaving();
  ToggleColours colours;

  colours.m_fill = isOn ? COLOUR_IVORY : wxNullColour;
  colours.m_text = isOn ? COLOUR_INK : COLOUR_TEXT;
  colours.m_border = isOn ? COLOUR_IVORY : COLOUR_BORDER;
  if (isMemory) {
    colours.m_IsBorderDashed
      = !isOn && p_organ->GetSetter()->IsGeneralEmpty(item.m_index);
    if (isToSave)
      colours.m_border = COLOUR_ACCENT;
  } else if (isToSave && !isOn)
    // The presets of the organ are not overwritten from here
    colours.m_text = COLOUR_BORDER;
  DrawButton(
    gc,
    item,
    wxString::Format(wxT("%u"), item.m_index + 1),
    TEXT_SIZE,
    colours,
    item.m_rect.GetHeight() / 2.0 - 1);
}

void GOPlayCanvas::DrawItem(
  wxGraphicsContext &gc, const Item &item, bool isHovered) {
  const double radius = 6 * m_scale;
  const wxColour buttonBorder = isHovered ? COLOUR_HOVER_BORDER : COLOUR_BORDER;
  const wxColour deviceColour = isHovered ? COLOUR_ACCENT_TEXT : COLOUR_TEXT;
  const int leftMiddle = wxALIGN_CENTRE_VERTICAL;
  const int centre = wxALIGN_CENTRE_VERTICAL | wxALIGN_CENTRE_HORIZONTAL;

  // Draws the state of the device as a small lamp before the text
  auto drawDevice = [&](const wxString &text, bool isWorking) {
    const int lampSize = Scale(11);
    wxRect textRect = item.m_rect;

    draw_box(
      gc,
      wxRect(
        item.m_rect.GetX() + Scale(8),
        item.m_rect.GetY() + (item.m_rect.GetHeight() - lampSize) / 2,
        lampSize,
        lampSize),
      lampSize / 2.0 - 1,
      isWorking ? COLOUR_PIPE_LIGHT : wxNullColour,
      isWorking ? COLOUR_PIPE_LIGHT : COLOUR_ACCENT,
      std::max(Scale(2), 1));
    textRect.SetX(textRect.GetX() + Scale(28));
    textRect.SetWidth(textRect.GetWidth() - Scale(28));
    DrawTextLine(
      gc, text, textRect, TEXT_SIZE, false, deviceColour, leftMiddle);
  };
  auto drawLabel = [&](const wxString &text) {
    DrawTextLine(
      gc, text, item.m_rect, TEXT_SIZE, false, COLOUR_TEXT, leftMiddle);
  };

  switch (item.m_type) {
  case ItemType::MIDI_DEVICE:
    drawDevice(m_MidiDeviceText, m_HasActiveMidiDevice);
    break;
  case ItemType::AUDIO_DEVICE:
    drawDevice(m_AudioDeviceText, p_organ->IsOrganStarted());
    break;
  case ItemType::VOLUME: {
    const int gain = p_organ->GetGain();
    const int silentGain = GOPlayModel::SILENT_GAIN_DB;
    const double position = std::clamp(
      (gain - silentGain)
        / (double)(GOOrganController::MAX_GAIN_DB - silentGain),
      0.0,
      1.0);

    drawLabel(_("Volume"));
    DrawTextLine(
      gc,
      gain <= silentGain ? wxString(_("Off"))
                         : wxString::Format(_("%d dB"), gain),
      item.m_rect,
      TEXT_SIZE,
      false,
      COLOUR_TEXT,
      wxALIGN_RIGHT | wxALIGN_CENTRE_VERTICAL);
    DrawSlider(gc, GetSliderRect(item), position);
  } break;
  case ItemType::OTHER_WINDOWS:
    DrawTextLine(
      gc,
      m_OtherWindowsText,
      item.m_rect,
      TEXT_SIZE,
      false,
      deviceColour,
      centre);
    break;
  case ItemType::SETTINGS:
    DrawTextLine(
      gc, _("Settings"), item.m_rect, TEXT_SIZE, false, deviceColour, centre);
    break;
  case ItemType::PANIC:
    DrawButton(
      gc,
      item,
      _("Stop all sound"),
      TEXT_SIZE,
      {isHovered ? COLOUR_PANEL : wxNullColour,
       COLOUR_ACCENT_TEXT,
       COLOUR_ACCENT},
      radius);
    break;
  case ItemType::STATUS:
    DrawStatus(gc, item);
    break;
  case ItemType::FIX:
    DrawButton(
      gc,
      item,
      m_status.m_FixLabel,
      TEXT_SIZE,
      {isHovered ? COLOUR_ACCENT_TEXT : COLOUR_ACCENT,
       COLOUR_INK,
       wxNullColour},
      radius);
    break;
  case ItemType::PIPES:
    DrawPipes(gc, item);
    break;
  case ItemType::DIVISION_TITLE:
    DrawDivisionTitle(gc, item);
    break;
  case ItemType::DIVISION_CLEAR:
    DrawTextLine(
      gc,
      _("Clear"),
      item.m_rect,
      TEXT_SIZE,
      false,
      GOPlayModel::canBeCleared(GetDivision(item.m_DivisionI)) ? deviceColour
                                                               : COLOUR_BORDER,
      centre);
    break;
  case ItemType::STOP:
    DrawStop(gc, item);
    break;
  case ItemType::LINK: {
    const GOPlayModel::Control &control
      = GetDivision(item.m_DivisionI).m_links[item.m_index];
    const bool isOn = control.p_drawstop->IsEngaged();

    DrawButton(
      gc,
      item,
      control.m_name,
      TEXT_SIZE - 1,
      {isOn ? COLOUR_IVORY : COLOUR_PANEL,
       isOn ? COLOUR_INK : COLOUR_TEXT,
       isOn ? COLOUR_IVORY : buttonBorder},
      item.m_rect.GetHeight() / 2.0 - 1);
  } break;
  case ItemType::SWELL:
    DrawSwell(gc, item);
    break;
  case ItemType::MANUAL_TAB: {
    const bool isViewed = item.m_DivisionI == m_ViewedDivisionI;

    DrawButton(
      gc,
      item,
      GetDivision(item.m_DivisionI).m_name,
      TEXT_SIZE,
      {isViewed ? COLOUR_IVORY : COLOUR_PANEL,
       isViewed ? COLOUR_INK : COLOUR_TEXT,
       isHovered && !isViewed ? COLOUR_HOVER_BORDER : wxNullColour},
      radius);
  } break;
  case ItemType::PLAYED_BY:
    DrawTextLine(
      gc,
      m_PlayedByText,
      item.m_rect,
      TEXT_SIZE,
      false,
      COLOUR_SECONDARY_TEXT,
      leftMiddle);
    break;
  case ItemType::CONNECT_KEYBOARD:
    DrawTextLine(
      gc,
      _("Set up keyboard"),
      item.m_rect,
      TEXT_SIZE,
      false,
      isHovered ? COLOUR_TEXT : COLOUR_ACCENT_TEXT,
      centre);
    break;
  case ItemType::KEY:
    DrawKey(gc, item);
    break;
  case ItemType::PRESETS_LABEL:
    drawLabel(_("Presets"));
    break;
  case ItemType::MEMORIES_LABEL:
    drawLabel(IsSaving() ? _("Pick a slot") : _("My combinations"));
    break;
  case ItemType::PRESET:
  case ItemType::MEMORY:
    DrawCombination(gc, item);
    break;
  case ItemType::SAVE: {
    const bool isSaving = IsSaving();

    DrawButton(
      gc,
      item,
      isSaving ? _("Cancel") : _("Save stops"),
      TEXT_SIZE,
      {isSaving ? COLOUR_ACCENT : wxNullColour,
       isSaving ? COLOUR_INK : COLOUR_TEXT,
       isSaving ? COLOUR_ACCENT : COLOUR_SECONDARY_TEXT},
      radius);
  } break;
  case ItemType::TRANSPOSE_LABEL:
    drawLabel(_("Transpose"));
    break;
  case ItemType::TRANSPOSE_DOWN:
  case ItemType::TRANSPOSE_UP:
    DrawButton(
      gc,
      item,
      item.m_type == ItemType::TRANSPOSE_UP ? wxString(wxT("+")) : WX_MINUS,
      PITCH_SIZE,
      {wxNullColour, COLOUR_TEXT, buttonBorder},
      radius);
    break;
  case ItemType::TRANSPOSE_VALUE: {
    const int transpose = p_organ->GetSettings().Transpose();

    DrawTextLine(
      gc,
      wxString::Format(transpose ? wxT("%+d") : wxT("%d"), transpose),
      item.m_rect,
      20,
      true,
      COLOUR_TEXT,
      centre);
  } break;
  }
}

/*
 * state
 */

const GOPlayModel::Division &GOPlayCanvas::GetDivision(
  unsigned divisionI) const {
  return m_model->GetDivisions()[divisionI];
}

const GOPlayModel::Division &GOPlayCanvas::GetViewedDivision() const {
  return GetDivision(m_ViewedDivisionI);
}

bool GOPlayCanvas::IsSaving() const {
  return p_organ->GetSetter()->GetState().isSetActive;
}

GOButtonControl *GOPlayCanvas::GetCombinationButton(const Item &item) const {
  return item.m_type == ItemType::PRESET
    ? p_organ->GetGeneral(item.m_index)
    : p_organ->GetButtonControl(get_memory_button_name(item.m_index));
}

wxRect GOPlayCanvas::GetSliderRect(const Item &item) const {
  const int knobSize = Scale(20);
  wxRect rect = item.m_rect;

  if (item.m_type == ItemType::VOLUME) {
    const int valueWidth = Scale(66);
    const int sliderWidth = Scale(130);

    rect.SetX(rect.GetX() + rect.GetWidth() - valueWidth - sliderWidth);
    rect.SetWidth(sliderWidth);
  } else {
    rect.Deflate(Scale(10), 0);
    rect.SetY(rect.GetY() + rect.GetHeight() - knobSize - Scale(14));
    rect.SetHeight(knobSize);
  }
  return rect;
}

wxString GOPlayCanvas::GetToolTipText(const Item &item) const {
  wxString text;

  switch (item.m_type) {
  case ItemType::MIDI_DEVICE:
    text = _("Choose MIDI devices");
    break;
  case ItemType::AUDIO_DEVICE:
    text = _("Choose a sound output");
    break;
  case ItemType::STOP:
    text = GetDivision(item.m_DivisionI)
             .m_stops[item.m_index]
             .p_drawstop->GetName();
    break;
  case ItemType::LINK:
    text = GetDivision(item.m_DivisionI).m_links[item.m_index].m_name;
    break;
  case ItemType::SWELL:
    text = wxString::Format(
      _("Swell pedal: %s"),
      GetDivision(item.m_DivisionI).mp_swells[item.m_index]->GetName());
    break;
  case ItemType::PRESET:
    text = wxString::Format(_("Preset %u of this organ"), item.m_index + 1);
    break;
  case ItemType::MEMORY:
    if (IsSaving())
      text = wxString::Format(
        _("Save the stops that are on to combination %u"), item.m_index + 1);
    else if (p_organ->GetSetter()->IsGeneralEmpty(item.m_index))
      text = _("Empty. Click \"Save stops\" first to fill it");
    else
      text = wxString::Format(_("My combination %u"), item.m_index + 1);
    break;
  default:
    break;
  }
  return text;
}

bool GOPlayCanvas::UpdateTexts() {
  wxString midiText;
  wxString audioText;
  wxString playedByText;
  unsigned nActiveDevices = 0;

  for (const GOMidiPort *pPort : r_MidiSystem.GetInDevices())
    if (pPort->IsActive()) {
      if (!nActiveDevices++)
        midiText = pPort->GetName();
    }
  if (nActiveDevices > 1)
    midiText += wxString::Format(wxT(" +%u"), nActiveDevices - 1);
  else if (!nActiveDevices)
    midiText = _("No keyboard");

  if (p_organ->IsOrganStarted()) {
    const std::vector<GOAudioDeviceConfig> &audioDevices
      = p_organ->GetSettings().GetAudioDeviceConfig();

    audioText = audioDevices.empty() ? wxString(wxEmptyString)
                                     : audioDevices.front().GetPhysicalName();
    if (audioText.IsEmpty() && !audioDevices.empty())
      audioText = audioDevices.front().GetLogicalName();
    if (audioText.IsEmpty())
      audioText = _("Default sound output");
  } else
    audioText = _("Sound is off");

  const GOMidiReceiver *const pReceiver
    = GetViewedDivision().p_manual->GetMidiReceiver();
  bool isAssigned = false;

  for (unsigned n = pReceiver ? pReceiver->GetEventCount() : 0, i = 0; i < n;
       i++)
    if (!pReceiver->GetEvent(i).IsEmpty())
      isAssigned = true;
  if (!nActiveDevices)
    playedByText = _("No MIDI keyboard is connected. Click a key to hold it.");
  else if (isAssigned)
    playedByText = _("Played from a MIDI keyboard. Click a key to hold it.");
  else
    playedByText = _("No MIDI keyboard plays this manual yet.");

  const wxString otherWindowsText = r_GuiOrgan.IsPlayScreenOnly()
    ? _("Show other windows")
    : _("Hide other windows");
  const bool hasActiveDevice = nActiveDevices > 0;
  const bool isChanged = midiText != m_MidiDeviceText
    || audioText != m_AudioDeviceText || playedByText != m_PlayedByText
    || hasActiveDevice != m_HasActiveMidiDevice
    || otherWindowsText != m_OtherWindowsText;

  m_HasActiveMidiDevice = hasActiveDevice;
  m_MidiDeviceText = midiText;
  m_AudioDeviceText = audioText;
  m_PlayedByText = playedByText;
  m_OtherWindowsText = otherWindowsText;
  return isChanged;
}

void GOPlayCanvas::UpdateStatus() {
  const GOPlayModel::Status status = m_model->GetStatus(
    GetViewedDivision(), p_organ->IsOrganStarted(), p_organ->GetGain());
  const bool isFixChanged = status.m_fix != m_status.m_fix
    || status.m_FixLabel != m_status.m_FixLabel;
  const bool isTextChanged = status.m_headline != m_status.m_headline
    || status.m_detail != m_status.m_detail;
  const bool isAudibleChanged = status.m_IsAudible != m_status.m_IsAudible;

  m_status = status;
  if (isFixChanged)
    // The button appears, disappears or changes its width
    UpdateLayout();
  else {
    if (isTextChanged)
      RefreshItems(ItemType::STATUS);
    if (isAudibleChanged)
      RefreshItems(ItemType::PIPES);
  }
}

void GOPlayCanvas::SetViewedDivision(unsigned divisionI) {
  if (divisionI != m_ViewedDivisionI) {
    m_ViewedDivisionI = divisionI;
    UpdateTexts();
    UpdateStatus();
    UpdateLayout();
  }
}

/*
 * actions
 */

void GOPlayCanvas::SendCommand(int commandId, const wxString &argument) {
  wxCommandEvent event(wxEVT_MENU, commandId);

  event.SetString(argument);
  wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(event);
}

void GOPlayCanvas::OpenSettings(const wxString &pageName) {
  SendCommand(ID_SETTINGS, pageName);
}

void GOPlayCanvas::ApplyFix() {
  switch (m_status.m_fix) {
  case GOPlayModel::Status::Fix::OPEN_AUDIO_SETTINGS:
    OpenSettings(GOSettingsDialog::PAGE_AUDIO);
    break;
  case GOPlayModel::Status::Fix::TURN_VOLUME_UP: {
    const int initialGain = p_organ->GetSettings().Volume();

    p_organ->SetGain(
      initialGain > GOPlayModel::SILENT_GAIN_DB ? initialGain
                                                : FALLBACK_GAIN_DB);
  } break;
  case GOPlayModel::Status::Fix::TURN_ON_STOP:
    m_status.p_FixDrawstop->SetButtonState(true);
    break;
  case GOPlayModel::Status::Fix::NONE:
    break;
  }
}

void GOPlayCanvas::PushCombination(const Item &item) {
  GOSetter &setter = *p_organ->GetSetter();
  GOButtonControl *const pButton = GetCombinationButton(item);
  const bool isSaving = IsSaving();
  const bool isMemory = item.m_type == ItemType::MEMORY;
  const bool isToPush = isMemory
    ? isSaving || !setter.IsGeneralEmpty(item.m_index)
    // Do not overwrite the presets of the organ
    : !isSaving;

  if (pButton && isToPush) {
    pButton->Push();
    // One press of "Save stops" stores only one combination
    if (isSaving)
      setter.SetterActive(false);
    RefreshItems(ItemType::MEMORY);
  }
}

void GOPlayCanvas::MoveSlider(const Item &item, int x) {
  const wxRect rect = GetSliderRect(item);
  const int knobSize = Scale(20);
  const double position = std::clamp(
    (x - rect.GetX() - knobSize / 2)
      / (double)std::max(rect.GetWidth() - knobSize, 1),
    0.0,
    1.0);

  if (item.m_type == ItemType::VOLUME) {
    const int silentGain = GOPlayModel::SILENT_GAIN_DB;
    const int gain
      = silentGain
      + (int)std::lround(
          position * (GOOrganController::MAX_GAIN_DB - silentGain));

    p_organ->SetGain(gain > silentGain ? gain : GOOrganController::MIN_GAIN_DB);
  } else
    GetDivision(item.m_DivisionI)
      .mp_swells[item.m_index]
      ->SetEnclosureValue(std::lround(position * MAX_ENCLOSURE_VALUE));
}

void GOPlayCanvas::ScrollSlider(const Item &item, int nSteps) {
  if (item.m_type == ItemType::VOLUME)
    p_organ->SetGain(
      std::max(p_organ->GetGain(), GOPlayModel::SILENT_GAIN_DB) + nSteps);
  else {
    GOEnclosure &enclosure
      = *GetDivision(item.m_DivisionI).mp_swells[item.m_index];

    enclosure.SetEnclosureValue(std::clamp(
      enclosure.GetEnclosureValue() + nSteps * ENCLOSURE_WHEEL_STEP,
      0,
      MAX_ENCLOSURE_VALUE));
  }
}

void GOPlayCanvas::ActivateItem(const Item &item) {
  const auto pushSetterButton = [this](const wxString &name) {
    GOButtonControl *const pButton = p_organ->GetButtonControl(name);

    if (pButton)
      pButton->Push();
  };

  switch (item.m_type) {
  case ItemType::MIDI_DEVICE:
    OpenSettings(GOSettingsDialog::PAGE_MIDI_DEVICES);
    break;
  case ItemType::AUDIO_DEVICE:
    OpenSettings(GOSettingsDialog::PAGE_AUDIO);
    break;
  case ItemType::SETTINGS:
    OpenSettings(wxEmptyString);
    break;
  case ItemType::OTHER_WINDOWS:
    SendCommand(ID_PLAY_SCREEN_ONLY);
    break;
  case ItemType::PANIC:
    SendCommand(ID_AUDIO_PANIC);
    break;
  case ItemType::FIX:
    ApplyFix();
    break;
  case ItemType::DIVISION_CLEAR:
    GOPlayModel::clearDivision(GetDivision(item.m_DivisionI));
    break;
  case ItemType::STOP:
    GetDivision(item.m_DivisionI).m_stops[item.m_index].p_drawstop->Push();
    break;
  case ItemType::LINK:
    GetDivision(item.m_DivisionI).m_links[item.m_index].p_drawstop->Push();
    break;
  case ItemType::MANUAL_TAB:
    SetViewedDivision(item.m_DivisionI);
    break;
  case ItemType::CONNECT_KEYBOARD: {
    GOMidiObject *const pObject = FindMidiObject(item);

    if (pObject)
      r_GuiOrgan.ShowMIDIEventDialog(*pObject);
  } break;
  case ItemType::KEY: {
    GOManual &manual = *GetDivision(item.m_DivisionI).p_manual;

    manual.SetMidiNoteState(
      item.m_index, manual.IsKeyDown(item.m_index) ? 0 : KEY_PRESS_VELOCITY);
  } break;
  case ItemType::PRESET:
  case ItemType::MEMORY:
    PushCombination(item);
    break;
  case ItemType::SAVE:
    p_organ->GetSetter()->ToggleSetter();
    break;
  case ItemType::TRANSPOSE_DOWN:
    pushSetterButton(wxT("TransposeDown"));
    break;
  case ItemType::TRANSPOSE_UP:
    pushSetterButton(wxT("TransposeUp"));
    break;
  default:
    break;
  }
}

GOMidiObject *GOPlayCanvas::FindMidiObject(const Item &item) const {
  GOMidiObject *pObject = nullptr;

  switch (item.m_type) {
  case ItemType::STOP:
    pObject = GetDivision(item.m_DivisionI).m_stops[item.m_index].p_drawstop;
    break;
  case ItemType::LINK:
    pObject = GetDivision(item.m_DivisionI).m_links[item.m_index].p_drawstop;
    break;
  case ItemType::SWELL:
    pObject = GetDivision(item.m_DivisionI).mp_swells[item.m_index];
    break;
  case ItemType::MANUAL_TAB:
  case ItemType::CONNECT_KEYBOARD:
  case ItemType::KEY:
    pObject = GetDivision(item.m_DivisionI).p_manual;
    break;
  case ItemType::PRESET:
  case ItemType::MEMORY:
    pObject = GetCombinationButton(item);
    break;
  default:
    break;
  }
  return pObject;
}

/*
 * events
 */

wxRect GOPlayCanvas::GetPaintedRect(const Item &item) const {
  const int margin = Scale(6);

  return item.m_rect.Inflate(margin, margin);
}

int GOPlayCanvas::FindItemAt(const wxPoint &pos) const {
  const wxPoint contentPos = CalcUnscrolledPosition(pos);
  int foundItemI = -1;

  // The later items lie over the earlier ones
  for (int itemI = (int)m_items.size() - 1; itemI >= 0 && foundItemI < 0;
       itemI--)
    if (m_items[itemI].m_rect.Contains(contentPos))
      foundItemI = itemI;
  return foundItemI;
}

void GOPlayCanvas::RefreshItem(const Item &item) {
  wxRect rect = GetPaintedRect(item);

  rect.SetPosition(CalcScrolledPosition(rect.GetPosition()));
  RefreshRect(rect, false);
}

void GOPlayCanvas::RefreshItems(ItemType type) {
  for (const Item &item : m_items)
    if (item.m_type == type)
      RefreshItem(item);
}

void GOPlayCanvas::SetHoveredItem(int itemI) {
  if (itemI != m_HoveredItemI) {
    if (m_HoveredItemI >= 0)
      RefreshItem(m_items[m_HoveredItemI]);
    m_HoveredItemI = itemI;

    const wxString toolTip
      = itemI >= 0 ? GetToolTipText(m_items[itemI]) : wxString();

    if (itemI >= 0)
      RefreshItem(m_items[itemI]);
    if (toolTip.IsEmpty())
      UnsetToolTip();
    else
      SetToolTip(toolTip);
  }
}

void GOPlayCanvas::ControlChanged(GOControl *pControl) {
  const GOManual *const pManual = dynamic_cast<GOManual *>(pControl);
  const auto &divisions = m_model->GetDivisions();

  if (pManual) {
    // Follow the player to another manual
    if (
      pManual != GetViewedDivision().p_manual && pManual->IsAnyKeyPressed()
      && !GetViewedDivision().p_manual->IsAnyKeyPressed())
      for (unsigned nDivisions = divisions.size(), divisionI = 0;
           divisionI < nDivisions;
           divisionI++)
        if (divisions[divisionI].p_manual == pManual)
          SetViewedDivision(divisionI);
    if (pManual == GetViewedDivision().p_manual) {
      RefreshItems(ItemType::KEY);
      RefreshItems(ItemType::PIPES);
    }
  } else if (dynamic_cast<GOEnclosure *>(pControl))
    RefreshItems(ItemType::SWELL);
  else if (dynamic_cast<GODrawstop *>(pControl)) {
    RefreshItems(ItemType::STOP);
    RefreshItems(ItemType::LINK);
    RefreshItems(ItemType::DIVISION_TITLE);
    RefreshItems(ItemType::DIVISION_CLEAR);
  } else if (dynamic_cast<GOLabelControl *>(pControl)) {
    // The labels tell about the changed gain and the changed transposition
    RefreshItems(ItemType::VOLUME);
    RefreshItems(ItemType::TRANSPOSE_VALUE);
  } else {
    // Some of the setter buttons or the generals
    RefreshItems(ItemType::PRESET);
    RefreshItems(ItemType::MEMORIES_LABEL);
    RefreshItems(ItemType::MEMORY);
    RefreshItems(ItemType::SAVE);
  }
  UpdateStatus();
}

void GOPlayCanvas::OnPaint(wxPaintEvent &event) {
  wxAutoBufferedPaintDC dc(this);
  std::unique_ptr<wxGraphicsContext> oGc(wxGraphicsContext::Create(dc));

  if (oGc) {
    wxRect updateRect = GetUpdateRegion().GetBox();

    updateRect.SetPosition(CalcUnscrolledPosition(updateRect.GetPosition()));

    const wxPoint origin = CalcScrolledPosition(wxPoint(0, 0));
    auto fillRect = [&oGc](const wxRect &rect) {
      oGc->DrawRectangle(
        rect.GetX(), rect.GetY(), rect.GetWidth(), rect.GetHeight());
    };

    oGc->Translate(origin.x, origin.y);
    oGc->Clip(
      updateRect.GetX(),
      updateRect.GetY(),
      updateRect.GetWidth(),
      updateRect.GetHeight());
    oGc->SetPen(*wxTRANSPARENT_PEN);
    oGc->SetBrush(wxBrush(COLOUR_GROUND));
    fillRect(updateRect);
    if (p_organ) {
      oGc->SetBrush(wxBrush(COLOUR_BAR));
      fillRect(m_HeaderRect);
      fillRect(m_FooterRect);
      oGc->SetBrush(oGc->CreateLinearGradientBrush(
        0,
        m_BandRect.GetY(),
        0,
        m_BandRect.GetY() + m_BandRect.GetHeight(),
        COLOUR_BAND_TOP,
        COLOUR_PANEL));
      fillRect(m_BandRect);

      // The name of the organ takes the place left by the devices
      const int padding = Scale(PADDING);
      int nameRight = m_HeaderRect.GetWidth();

      for (const Item &item : m_items)
        if (item.m_type == ItemType::MIDI_DEVICE)
          nameRight = item.m_rect.GetX();
      DrawTextLine(
        *oGc,
        p_organ->GetOrganName(),
        wxRect(
          padding,
          0,
          std::max(nameRight - padding - Scale(14), 1),
          m_HeaderRect.GetHeight()),
        TITLE_SIZE - 2,
        true,
        COLOUR_TEXT,
        wxALIGN_CENTRE_VERTICAL);

      for (int nItems = m_items.size(), itemI = 0; itemI < nItems; itemI++) {
        const Item &item = m_items[itemI];

        if (updateRect.Intersects(GetPaintedRect(item)))
          DrawItem(*oGc, item, itemI == m_HoveredItemI);
      }
    }
  }
}

void GOPlayCanvas::OnSize(wxSizeEvent &event) {
  UpdateLayout();
  event.Skip();
}

void GOPlayCanvas::OnRefreshTimer(wxTimerEvent &event) {
  // A drag must not lose its item
  if (p_organ && m_DraggedItemI < 0) {
    if (UpdateTexts())
      UpdateLayout();
    UpdateStatus();
  }
}

void GOPlayCanvas::OnLeftDown(wxMouseEvent &event) {
  const int itemI = FindItemAt(event.GetPosition());

  SetFocus();
  if (itemI >= 0) {
    // The items may be laid out again during the action
    const Item item = m_items[itemI];

    if (item.m_type == ItemType::VOLUME || item.m_type == ItemType::SWELL) {
      m_DraggedItemI = itemI;
      CaptureMouse();
      MoveSlider(item, CalcUnscrolledPosition(event.GetPosition()).x);
    } else
      ActivateItem(item);
  }
}

void GOPlayCanvas::OnLeftUp(wxMouseEvent &event) {
  if (HasCapture())
    ReleaseMouse();
  m_DraggedItemI = -1;
}

void GOPlayCanvas::OnRightDown(wxMouseEvent &event) {
  const int itemI = FindItemAt(event.GetPosition());
  GOMidiObject *const pObject
    = itemI >= 0 ? FindMidiObject(m_items[itemI]) : nullptr;

  if (pObject)
    r_GuiOrgan.ShowMIDIEventDialog(*pObject);
}

void GOPlayCanvas::OnMotion(wxMouseEvent &event) {
  if (m_DraggedItemI >= 0) {
    const Item item = m_items[m_DraggedItemI];

    MoveSlider(item, CalcUnscrolledPosition(event.GetPosition()).x);
  } else
    SetHoveredItem(FindItemAt(event.GetPosition()));
}

void GOPlayCanvas::OnLeave(wxMouseEvent &event) { SetHoveredItem(-1); }

void GOPlayCanvas::OnWheel(wxMouseEvent &event) {
  const int itemI = FindItemAt(event.GetPosition());
  const int nSteps = event.GetWheelRotation() > 0 ? 1 : -1;
  const bool isSlider = itemI >= 0
    && (m_items[itemI].m_type == ItemType::VOLUME
        || m_items[itemI].m_type == ItemType::SWELL);

  if (isSlider) {
    const Item item = m_items[itemI];

    ScrollSlider(item, nSteps);
  } else
    event.Skip();
}

void GOPlayCanvas::OnCaptureLost(wxMouseCaptureLostEvent &event) {
  m_DraggedItemI = -1;
}

void GOPlayCanvas::OnKeyDown(wxKeyEvent &event) {
  // The same as on the other panels
  if (p_organ && !event.AltDown()) {
    const int key = GOKeyConvert::wXKtoVK(event.GetKeyCode());

    p_organ->GetSetter()->SetterActive(
      event.ShiftDown() || event.GetKeyCode() == WXK_SHIFT);
    if (key)
      p_organ->HandleKey(key);
  }
  event.Skip();
}

void GOPlayCanvas::OnKeyUp(wxKeyEvent &event) {
  if (p_organ && event.GetKeyCode() == WXK_SHIFT)
    p_organ->GetSetter()->SetterActive(false);
  event.Skip();
}
