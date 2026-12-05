# The Cardputer's menus on a PC (32-bit, with the PC build's core): make && ./preview
SRC := ../../cardputer/src
CORE := ../../core
HOSTOBJ := $(filter-out ../../host/build/host.o ../../host/build/census.o,$(wildcard ../../host/build/core/*.o ../../host/build/core/*/*.o))
CXXFLAGS := -m32 -O1 -g -std=c++17 -Wall -Wno-unused-function -DUI_PREVIEW -Istub -I$(SRC) -I$(CORE) -I$(CORE)/data -I$(CORE)/miniz -DP8_PORT
CFLAGS := -m32 -O1 -g -Wall -I$(SRC) -I$(CORE)/miniz
preview: preview.cpp stub/stubs.cpp $(SRC)/Ui.cpp $(SRC)/Shelf.cpp $(SRC)/Menu.cpp $(SRC)/Splore.cpp $(SRC)/Compat.cpp $(SRC)/Brand.cpp $(SRC)/ui_assets.h bbs.o png_stream.o top_draw.o
	$(CXX) $(CXXFLAGS) -o $@ preview.cpp stub/stubs.cpp $(SRC)/Ui.cpp $(SRC)/Shelf.cpp $(SRC)/Menu.cpp $(SRC)/Splore.cpp $(SRC)/Compat.cpp $(SRC)/Brand.cpp bbs.o png_stream.o top_draw.o $(HOSTOBJ) -lm -lpthread
top_draw.o: $(SRC)/top_draw.c $(SRC)/top_draw.h
	$(CC) $(CFLAGS) -c $< -o $@
bbs.o: $(SRC)/bbs.c
	$(CC) $(CFLAGS) -c $< -o $@
png_stream.o: $(SRC)/png_stream.c
	$(CC) $(CFLAGS) -c $< -o $@
clean:
	rm -f preview *.o
