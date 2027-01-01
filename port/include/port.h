/* port.h - between the port's own files (port/src). */
#ifndef CVS2_PORT_H
#define CVS2_PORT_H
void port_renderer_install(void);          /* the NV2A back end: render_null.c, render_gpu.c */
void port_fatal(const char *text);         /* a message the player sees before the game ends */
int  cvs2_port_main(int argc, char **argv);
#endif
