#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <xcb/xcb.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

typedef struct {
	uint8_t *buffer;
	int bytes_per_row;
	int total_bytes;
	int WIDTH;
	int HEIGHT;
} Image_t;

bool open_image(const char *image_path, Image_t *image, int bytes_per_pixel) {
	int x, y, n;
	unsigned char *data = stbi_load(image_path, &x, &y, &n, 0);

	if (!data) return false;
	if (n < 1 || n > 4) {
		stbi_image_free(data);
		return false;
	}

	image->WIDTH = x;
	image->HEIGHT = y;
	image->bytes_per_row = x * bytes_per_pixel;
	image->total_bytes = image->bytes_per_row * y;

	image->buffer = malloc(image->total_bytes);
	if (!image->buffer) {
		stbi_image_free(data);
		return false;
	}

	int data_offset = 0;
	for (int _y = 0; _y < y; _y++) {
		for (int _x = 0; _x < x; _x++) {
			if (n == 1 || n == 2) {
				int offset = _x * bytes_per_pixel + _y * image->bytes_per_row;
				image->buffer[offset + 0] = data[data_offset];
				image->buffer[offset + 1] = data[data_offset];
				image->buffer[offset + 2] = data[data_offset];
				data_offset += 1;
				if (bytes_per_pixel == 4) {
					image->buffer[offset + 3] = 0;
					if (n == 2) {
						image->buffer[offset + 2] = data[data_offset + 1];
						data_offset += 1;
					}
				}
			}
			if (n == 3 || n == 4) {
				int offset = _x * bytes_per_pixel + _y * image->bytes_per_row;
				image->buffer[offset + 0] = data[data_offset + 2];
				image->buffer[offset + 1] = data[data_offset + 1];
				image->buffer[offset + 2] = data[data_offset + 0];
				data_offset += 3;
				if (bytes_per_pixel == 4) {
					image->buffer[offset + 3] = 0;
					if (n == 4) {
						image->buffer[offset + 3] = data[data_offset + 3];
						data_offset += 1;
					}
				}
			}
		}
	}

	stbi_image_free(data);
	return true;
}

xcb_window_t setup_window(xcb_connection_t *conn, xcb_screen_t *screen,
                          int WIDTH, int HEIGHT) {
	uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK;
	uint32_t values[] = {screen->black_pixel,
	                     XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_KEY_PRESS};

	xcb_window_t window = xcb_generate_id(conn);

	xcb_create_window(conn, XCB_COPY_FROM_PARENT, window, screen->root, 0, 0,
	                  WIDTH, HEIGHT, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
	                  screen->root_visual, mask, values);

	xcb_map_window(conn, window);

	return window;
}

xcb_gcontext_t setup_gcontext(xcb_connection_t *conn, xcb_screen_t *screen,
                              xcb_window_t window) {
	xcb_gcontext_t gc = xcb_generate_id(conn);
	uint32_t gmask = XCB_GC_FOREGROUND | XCB_GC_BACKGROUND;
	uint32_t gvalues[] = {screen->black_pixel, screen->white_pixel};

	xcb_create_gc(conn, gc, window, gmask, gvalues);

	return gc;
}

int bpp_by_depth(xcb_connection_t *conn, int depth) {
	const xcb_setup_t *setup = xcb_get_setup(conn);

	xcb_format_iterator_t fmt_iter = xcb_setup_pixmap_formats_iterator(setup);

	for (; fmt_iter.rem; xcb_format_next(&fmt_iter)) {
		if (fmt_iter.data->depth == depth) return fmt_iter.data->bits_per_pixel;
	}

	return 0;
}

int main(int argc, char *argv[]) {
	if (argc < 2) {
		printf("Usage: image_viewer [FILE]\n");
		return 1;
	}

	xcb_connection_t *conn = xcb_connect(NULL, NULL);
	xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(conn)).data;

	Image_t *image = malloc(sizeof(Image_t));
	if (!image) goto conn_free;

	const char *image_path = argv[1];
	int bytes_per_pixel = bpp_by_depth(conn, screen->root_depth) / 8;

	if (!open_image(image_path, image, bytes_per_pixel)) goto img_free;

	xcb_window_t window =
	    setup_window(conn, screen, image->WIDTH, image->HEIGHT);

	xcb_gcontext_t gc = setup_gcontext(conn, screen, window);

	const int max_xcb_payload = xcb_get_maximum_request_length(conn) * 4;

	xcb_pixmap_t pixmap = xcb_generate_id(conn);
	xcb_create_pixmap(conn, screen->root_depth, pixmap, window, image->WIDTH,
	                  image->HEIGHT);

	xcb_flush(conn);


	bool quit = 0;
	while (!quit) {
		xcb_generic_event_t *event = xcb_poll_for_event(conn);
		if (event) {
			switch (event->response_type & ~0x80) {
				case XCB_EXPOSE: {
					if (image->total_bytes <= max_xcb_payload) {
						xcb_put_image(conn, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap,
						              gc, image->WIDTH, image->HEIGHT, 0, 0, 0,
						              screen->root_depth, image->total_bytes,
						              image->buffer);
						xcb_copy_area(conn, pixmap, window, gc, 0, 0, 0, 0,
						              image->WIDTH, image->HEIGHT);
					}

					else {
						int height = max_xcb_payload / image->bytes_per_row;
						int reps = image->HEIGHT / height;
						int remaining_height = image->HEIGHT - height * reps;
						image->total_bytes =
						    height * image->WIDTH * bytes_per_pixel;

						for (int i = 0; i < reps; i++) {
							xcb_put_image(
							    conn, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, gc,
							    image->WIDTH, height, 0, height * i, 0,
							    screen->root_depth, image->total_bytes,
							    (image->bytes_per_row * (height * i)) +
							        image->buffer);

							xcb_copy_area(conn, pixmap, window, gc, 0, 0, 0,
							              height * i, image->WIDTH, height);
						}

						if (remaining_height > 0) {
							image->total_bytes = remaining_height *
							                     image->WIDTH * bytes_per_pixel;
							xcb_put_image(
							    conn, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, gc,
							    image->WIDTH, remaining_height, 0,
							    height * reps, 0, screen->root_depth,
							    image->total_bytes,
							    (image->bytes_per_row * (height * reps)) +
							        image->buffer);

							xcb_copy_area(conn, pixmap, window, gc, 0, 0, 0,
							              height * reps, image->WIDTH,
							              remaining_height);
						}
					}

					xcb_flush(conn);
					break;
				}
				case XCB_KEY_PRESS: {
					xcb_key_press_event_t *ev = (xcb_key_press_event_t *)event;
					// 9 = Esc Key
					// 24 = q Key
					if (ev->detail == 9 || ev->detail == 24) quit = 1;
					break;
				}
			}
		}
	}

	free(image->buffer);
	free(image);
	xcb_disconnect(conn);
	return 0;

img_free:
	free(image);
conn_free:
	xcb_disconnect(conn);
	return 1;
}
