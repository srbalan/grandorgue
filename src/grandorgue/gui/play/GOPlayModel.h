/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOPLAYMODEL_H
#define GOPLAYMODEL_H

#include <vector>

#include <wx/string.h>

class GOCoupler;
class GODrawstop;
class GOEnclosure;
class GOManual;
class GOOrganModel;

/**
 * What the Play screen shows of an organ: its stops, couplers and swells
 * sorted by manual, and what the player would hear right now. It has no GUI
 * dependencies and does not copy any state: the states are always read from
 * the controls of the organ model, that must outlive this object.
 */
class GOPlayModel {
public:
  /** The gain in dB, at and below which the organ is considered inaudible */
  static constexpr int SILENT_GAIN_DB = -60;

  /** A control that the player switches on and off */
  struct Control {
    /** What the drawstop does */
    enum class Kind {
      STOP, // makes the keys sound
      LINK, // a coupler or a tremulant
      OTHER // anything else, for example a blower noise
    };

    GODrawstop *p_drawstop;
    Kind m_kind;
    wxString m_name;
    /** The pitch or the number of ranks cut from the name of a stop */
    wxString m_pitch;
    /** Whether the name of the stop belongs to the reed family */
    bool m_IsReed;
  };

  /** The controls of one manual, or the ones that belong to no manual */
  struct Division {
    /** nullptr for the controls that belong to no manual */
    GOManual *p_manual;
    wxString m_name;
    std::vector<Control> m_stops;
    /** The couplers, tremulants and other controls */
    std::vector<Control> m_links;
    std::vector<GOEnclosure *> mp_swells;
  };

  /** The answer to the question "what do I hear when I press a key?" */
  struct Status {
    /** How the player may correct the problem */
    enum class Fix { NONE, OPEN_AUDIO_SETTINGS, TURN_VOLUME_UP, TURN_ON_STOP };

    wxString m_headline;
    wxString m_detail;
    Fix m_fix = Fix::NONE;
    /** The title of the button that applies the fix */
    wxString m_FixLabel;
    /** The stop to turn on, for Fix::TURN_ON_STOP only */
    GODrawstop *p_FixDrawstop = nullptr;
    /** Whether the pressed keys sound */
    bool m_IsAudible = false;
  };

private:
  GOOrganModel &r_OrganModel;
  std::vector<Division> m_divisions;

  /**
   * Classifies a drawstop. A switch is classified by the drawstops that it
   * controls, directly or through other switches
   * @param drawstop the drawstop
   * @param depth how many switches have been passed on the way to the drawstop
   * @return the kind of the drawstop
   */
  static Control::Kind getKind(const GODrawstop &drawstop, unsigned depth = 0);

  /**
   * Finds the only coupler that a drawstop engages
   * @param drawstop the coupler itself or a switch
   * @return the coupler or nullptr if there are none or several ones
   */
  static const GOCoupler *findCoupler(const GODrawstop &drawstop);

  /**
   * @param drawstop a coupler, a tremulant or a switch that controls them
   * @return the name that tells what the control does. If it can not be
   *   derived, then the name from the organ definition file
   */
  wxString GetLinkName(const GODrawstop &drawstop) const;

  /** Fills m_divisions with the manuals of the organ, without any controls */
  void AddDivisions();
  /** Adds all the drawstops that the player may use to their divisions */
  void AddControls();
  /**
   * Adds a drawstop to a division if it is not there yet
   * @param drawstop the drawstop
   * @param ioDivision the division
   */
  void AddControl(GODrawstop &drawstop, Division &ioDivision) const;
  /** Adds the enclosures to the manuals whose pipes they affect most */
  void AddSwells();

  /**
   * Counts the stops that a key of the manual makes sound
   * @param manual the manual
   * @param outNCoupled the number of the sounding stops of other manuals
   * @return the number of the sounding stops of the manual itself
   */
  unsigned CountSoundingStops(GOManual &manual, unsigned &outNCoupled) const;

public:
  /**
   * @param organModel the organ model. It must be completely loaded
   */
  explicit GOPlayModel(GOOrganModel &organModel);

  /** @return the manuals in the order of the organ definition file, followed
   *   by the controls that belong to no manual, if there are any */
  const std::vector<Division> &GetDivisions() const { return m_divisions; }

  /**
   * Splits a name like "Montre 8'" or "8' Montre" to the name itself and the
   * pitch. A mixture may have the number of ranks instead of the pitch
   * @param fullName the name from the organ definition file
   * @param outName the name without the pitch, never empty
   * @param outPitch the pitch or an empty string if there is no one
   */
  static void splitStopName(
    const wxString &fullName, wxString &outName, wxString &outPitch);

  /**
   * @param name the name of a stop
   * @return whether the stop seems to be a reed. It is a guess by the well
   *   known names and affects only the colour of the stop
   */
  static bool isReedName(const wxString &name);

  /**
   * @param midiNote the MIDI note number
   * @return the name of the note without the octave
   */
  static wxString getNoteName(unsigned midiNote);

  /**
   * @param division a division
   * @return the number of its engaged stops
   */
  static unsigned countEngagedStops(const Division &division);

  /**
   * @param division a division
   * @return whether clearDivision() has something to switch off
   */
  static bool canBeCleared(const Division &division);

  /**
   * Switches off all the stops, couplers and tremulants of a division. The
   * other controls keep their state
   * @param division the division
   */
  static void clearDivision(const Division &division);

  /**
   * Tells what the player hears when playing a division
   * @param division a division with a manual
   * @param isSoundOn whether the sound engine is working
   * @param gain the organ gain in dB
   * @return the message for the player
   */
  Status GetStatus(const Division &division, bool isSoundOn, int gain) const;
};

#endif /* GOPLAYMODEL_H */
