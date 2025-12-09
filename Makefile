TARGET = image_viewer
SRC = image_viewer.c
OUT = build

CXX = gcc
CFLAGS = -lxcb -lm

default: $(TARGET)

$(TARGET):
	mkdir -p $(OUT) 
	$(CXX) $(CFLAGS) $(SRC) -o $(OUT)/$(TARGET)

clean:
	rm -rf $(OUT)

