#pragma once
#include <wx/wx.h>
#include <wx/fileconf.h>
enum _OCPN_DLStatus { OCPN_DL_NO_ERROR, OCPN_DL_STARTED, OCPN_DL_FAILED };
enum OCPN_DLCondition { OCPN_DL_EVENT_TYPE_END };
class OCPN_downloadEvent : public wxEvent { public: OCPN_DLCondition getDLEventCondition(){return OCPN_DL_EVENT_TYPE_END;} _OCPN_DLStatus getDLEventStatus(){return OCPN_DL_NO_ERROR;} wxEvent* Clone() const override {return nullptr;} };
extern const wxEventType wxEVT_DOWNLOAD_EVENT;
inline wxFileConfig* GetOCPNConfigObject(){ return nullptr; }
inline bool OCPN_isOnline(){ return false; }
inline _OCPN_DLStatus OCPN_downloadFileBackground(const wxString&, const wxString&, wxEvtHandler*, long*){ return OCPN_DL_FAILED; }
inline void OCPN_cancelDownloadFileBackground(long){}
