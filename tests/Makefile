# Tests die zonder OpenCPN draaien (Linux, met Xvfb):
#   make -C tests alle
#   xvfb-run -a tests/test_afsluiten && xvfb-run -a tests/test_planner && tests/test_nts
alle: test_afsluiten test_planner test_nts test_euris

S = ../src
J = ../opencpn-libs/wxJSON
WX = $(shell wx-config --cxxflags)
WXLIBS = $(shell wx-config --libs std,aui)

test_afsluiten: test_afsluiten.cpp $(S)/afsluiten.cpp $(S)/ligplekvenster.cpp $(S)/lvbhb.cpp $(S)/gegevens.cpp
	$(CXX) -std=c++17 -O1 -Istub -I$(S) -I$(J)/include $(WX) $^ $(wildcard $(J)/src/*.cpp) $(WXLIBS) -o $@

test_planner: test_planner.cpp $(S)/netwerk.cpp $(S)/nts.cpp $(S)/reis.cpp $(S)/ui.cpp
	$(CXX) -std=c++17 -O1 -Istub -I$(S) -I$(J)/include $(WX) $^ $(wildcard $(J)/src/*.cpp) $(WXLIBS) -o $@

test_nts: test_nts.cpp $(S)/netwerk.cpp $(S)/nts.cpp $(S)/reis.cpp
	$(CXX) -std=c++17 -O1 -Istub -I$(S) -I$(J)/include $(WX) $^ $(wildcard $(J)/src/*.cpp) $(WXLIBS) -o $@

test_euris: test_euris.cpp $(S)/netwerk.cpp $(S)/nts.cpp $(S)/reis.cpp
	$(CXX) -std=c++17 -O1 -Istub -I$(S) -I$(J)/include $(WX) $^ $(wildcard $(J)/src/*.cpp) $(WXLIBS) -o $@

clean:
	rm -f test_afsluiten test_planner test_nts test_euris
