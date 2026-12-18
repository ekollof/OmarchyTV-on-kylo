/* Enumerate ALSA card controls via dlopened libasound. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct snd_ctl snd_ctl_t;
typedef struct snd_ctl_elem_id snd_ctl_elem_id_t;
typedef struct snd_ctl_elem_list snd_ctl_elem_list_t;
typedef struct snd_ctl_elem_info snd_ctl_elem_info_t;
typedef struct snd_ctl_elem_value snd_ctl_elem_value_t;

static void *sym(void *h, const char *n)
{
    return dlsym(h, n);
}

int main(int argc, char **argv)
{
    const char *card = argc > 1 ? argv[1] : "hw:2";
    setenv("ALSA_CONFIG_PATH", "/vendor/etc/alsa.conf", 0);
    void *lib = dlopen("/vendor/lib/libs/libasound.so.2", RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        printf("dlopen fail: %s\n", dlerror());
        return 1;
    }
    int (*ctl_open)(snd_ctl_t **, const char *, int) = sym(lib, "snd_ctl_open");
    int (*ctl_close)(snd_ctl_t *) = sym(lib, "snd_ctl_close");
    int (*elem_list_alloc)(snd_ctl_elem_list_t **) = sym(lib, "snd_ctl_elem_list_allocp");
    void (*elem_list_free)(snd_ctl_elem_list_t *) = sym(lib, "snd_ctl_elem_list_free");
    size_t (*elem_list_get_count)(snd_ctl_elem_list_t *) = sym(lib, "snd_ctl_elem_list_get_count");
    int (*elem_list_get_id)(snd_ctl_elem_list_t *, unsigned, snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_list_get_id");
    int (*elem_info_alloc)(snd_ctl_elem_info_t **) = sym(lib, "snd_ctl_elem_info_allocp");
    void (*elem_info_free)(snd_ctl_elem_info_t *) = sym(lib, "snd_ctl_elem_info_free");
    const char *(*elem_id_get_name)(snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_id_get_name");
    int (*elem_read)(snd_ctl_t *, snd_ctl_elem_value_t *) = sym(lib, "snd_ctl_elem_read");
    int (*elem_value_alloc)(snd_ctl_elem_value_t **) = sym(lib, "snd_ctl_elem_value_allocp");
    void (*elem_value_free)(snd_ctl_elem_value_t *) = sym(lib, "snd_ctl_elem_value_free");
    const char *(*elem_id_get_string)(snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_id_get_string");
    long (*elem_value_get_integer)(snd_ctl_elem_value_t *, unsigned) = sym(lib, "snd_ctl_elem_value_get_integer");
    int (*elem_value_get_enumerated)(snd_ctl_elem_value_t *, unsigned) = sym(lib, "snd_ctl_elem_value_get_enumerated");
    int (*elem_value_get_boolean)(snd_ctl_elem_value_t *, unsigned) = sym(lib, "snd_ctl_elem_value_get_boolean");
    void (*elem_set_id)(snd_ctl_elem_value_t *, const snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_value_set_id");
    unsigned int (*elem_info_get_type)(snd_ctl_elem_info_t *) = sym(lib, "snd_ctl_elem_info_get_type");
    int (*ctl_elem_info)(snd_ctl_t *, snd_ctl_elem_info_t *) = sym(lib, "snd_ctl_elem_info");
    void (*elem_info_set_id)(snd_ctl_elem_info_t *, const snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_info_set_id");
    snd_ctl_t *ctl = NULL;
    printf("opening %s...\n", card);
    fflush(stdout);
    if (ctl_open(&ctl, card, 0) < 0) {
        printf("ctl open %s failed\n", card);
        return 1;
    }
    printf("opened\n");
    fflush(stdout);
    int (*elem_list)(snd_ctl_t *, snd_ctl_elem_list_t *) = sym(lib, "snd_ctl_elem_list");
    snd_ctl_elem_list_t *list = NULL;
    elem_list_alloc(&list);
    if (elem_list(ctl, list) < 0) {
        printf("elem list failed\n");
        return 1;
    }
    size_t count = elem_list_get_count(list);
    printf("card %s: %zu controls\n", card, count);
    snd_ctl_elem_id_t *id = NULL;
    /* allocate via lib (snd_ctl_elem_id_allocp) */
    int (*id_alloc)(snd_ctl_elem_id_t **) = sym(lib, "snd_ctl_elem_id_allocp");
    void (*id_free)(snd_ctl_elem_id_t *) = sym(lib, "snd_ctl_elem_id_free");
    id_alloc(&id);
    snd_ctl_elem_info_t *info = NULL;
    elem_info_alloc(&info);
    snd_ctl_elem_value_t *val = NULL;
    elem_value_alloc(&val);
    for (size_t i = 0; i < count; i++) {
        if (elem_list_get_id(list, i, id) < 0)
            continue;
        const char *name = elem_id_get_name(id);
        elem_info_set_id(info, id);
        unsigned type = 0;
        if (ctl_elem_info(ctl, info) == 0)
            type = elem_info_get_type(info);
        elem_set_id(val, id);
        long iv = 0;
        int ev = -1, bv = -1;
        if (elem_read(ctl, val) == 0) {
            if (type == 1) /* boolean=1? enum order: none,boolean,integer,enumerated,... */
                bv = elem_value_get_boolean(val, 0);
            else if (type == 3)
                ev = elem_value_get_enumerated(val, 0);
            else
                iv = elem_value_get_integer(val, 0);
        }
        printf("[%zu] %s type=%u int=%ld enum=%d bool=%d str=%s\n", i, name,
               type, iv, ev, bv, elem_id_get_string(id));
    }
    id_free(id);
    elem_info_free(info);
    elem_value_free(val);
    elem_list_free(list);
    ctl_close(ctl);
    return 0;
}
