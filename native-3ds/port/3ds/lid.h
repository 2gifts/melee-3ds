#ifndef MP_LID_H
#define MP_LID_H
/* The lid, who needs the console awake while it is shut, and HOME (lid.c). */
enum { MP_AWAKE_SOUND_TEST = 1, MP_AWAKE_ONLINE = 2 };

int mp_native_lid(void); /* 1 shut, 0 open, -1 unknown */
void mp_native_keep_awake(unsigned who, unsigned on); /* ONLINE also holds the Wi-Fi */
int mp_native_refuse_home(unsigned on); /* every frame; 1 if HOME was pressed and refused */
void mp_native_lid_exit(void); /* sleep and HOME as usual again */
#endif
