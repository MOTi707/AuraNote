CXX      := D:/002 Software/msys32/ucrt64/bin/g++.exe
WINDRES  := D:/002 Software/msys32/ucrt64/bin/windres.exe

TARGET   := bin/AuraNote.exe
OBJDIR   := build

CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -municode -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00
LDFLAGS  := -municode -mwindows -O2 -s -static -static-libgcc -static-libstdc++
LIBS     := -lgdiplus -ldwmapi -lshell32 -lcomctl32 -lole32 -ladvapi32 -luser32 -lgdi32 -luxtheme -lwinmm -luuid

SRCS := src/main.cpp src/storage.cpp src/win_effects.cpp src/tray.cpp src/main_window.cpp src/note_card_window.cpp src/reminder_dialog.cpp src/reminder_toast.cpp
OBJS := $(patsubst src/%.cpp,$(OBJDIR)/%.o,$(SRCS)) $(OBJDIR)/app_res.o

all: $(TARGET)

$(TARGET): $(OBJS)
	@if not exist bin mkdir bin
	$(CXX) $(OBJS) -o $@ $(LDFLAGS) $(LIBS)

$(OBJDIR)/%.o: src/%.cpp
	@if not exist $(OBJDIR) mkdir $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJDIR)/app_res.o: res/app.rc res/app.manifest
	@if not exist $(OBJDIR) mkdir $(OBJDIR)
	$(WINDRES) --include-dir=res -i res/app.rc -o $@

clean:
	@if exist $(OBJDIR) rmdir /s /q $(OBJDIR)
	@if exist bin rmdir /s /q bin

.PHONY: all clean
