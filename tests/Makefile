# Tests die zonder OpenCPN draaien (Linux, met Xvfb):
#   make -C tests && xvfb-run -a tests/test_afsluiten
S = ../src
J = ../opencpn-libs/wxJSON
WX = $(shell wx-config --cxxflags)
WXLIBS = $(shell wx-config --libs std,aui)

test_afsluiten: test_afsluiten.cpp $(S)/afsluiten.cpp $(S)/ligplekvenster.cpp $(S)/lvbhb.cpp $(S)/gegevens.cpp
	$(CXX) -std=c++17 -O1 -Istub -I$(S) -I$(J)/include $(WX) $^ $(wildcard $(J)/src/*.cpp) $(WXLIBS) -o $@

clean:
	rm -f test_afsluiten
