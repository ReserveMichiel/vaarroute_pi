// License: GPLv3+
#include "icoon.h"
#include <wx/dcmemory.h>
#include <wx/image.h>

wxBitmap MaakPluginIcoon(int maat) {
  wxBitmap bmp(maat, maat, 32);
  wxMemoryDC dc(bmp);
  dc.SetBackground(*wxWHITE_BRUSH);
  dc.Clear();
  // water
  dc.SetPen(wxPen(wxColour(133, 183, 235), maat / 5));
  dc.DrawLine(maat / 6, maat - maat / 6, maat - maat / 6, maat / 6);
  // route
  dc.SetPen(wxPen(wxColour(83, 74, 183), maat / 14 + 1));
  dc.DrawLine(maat / 6, maat - maat / 6, maat - maat / 6, maat / 6);
  // brug
  dc.SetPen(wxPen(wxColour(60, 60, 60), maat / 12 + 1));
  dc.DrawLine(maat / 4, maat / 4, maat - maat / 4, maat - maat / 4);
  dc.SelectObject(wxNullBitmap);
  wxImage img = bmp.ConvertToImage();
  img.SetMaskColour(255, 255, 255);
  return wxBitmap(img);
}
