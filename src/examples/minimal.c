#include "calque.h"

#include <stdio.h>
#include <stdlib.h>

static int convert(const char *input, const char *output)
{
    int status;
    CqImage *image = cq_image_read(input, 0, &status);
    if (!image)
        return status;

    CqDrawing *drawing = cq_drawing_alloc(image, NULL, 0, &status);
    cq_image_free(&image);
    if (!drawing)
        return status;

    status = cq_drawing_write(drawing, output, NULL, 0);
    cq_drawing_free(&drawing);
    return status;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        (void)fputs("minimal source.png destination.svg\n", stderr);
        return EXIT_FAILURE;
    }

    int status = convert(argv[1], argv[2]);
    if (status < 0) {
        (void)fprintf(stderr, "%s\n", cq_message(status));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
