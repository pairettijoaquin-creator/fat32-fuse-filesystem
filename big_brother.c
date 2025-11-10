#include "big_brother.h"
#include "fat_table.h"
#include "fat_util.h"
#include "fat_volume.h"
#include <gmodule.h>
#include <stdio.h>
#include <string.h>

int bb_create_bb_directory_in_cluster(fat_volume vol, u32 cluster);
bool bb_verify_orphan_directory(fat_volume vol, u32 cluster);

int bb_is_log_file_dentry(fat_dir_entry dir_entry) {
    return strncmp(LOG_FILE_BASENAME, (char *)(dir_entry->base_name), 2) == 0 &&
           strncmp(LOG_FILE_EXTENSION, (char *)(dir_entry->extension), 3) == 0;
}

int bb_is_log_filepath(char *filepath) {
    return strncmp(BB_LOG_FILE, filepath, 8) == 0;
}

int bb_is_log_dirpath(char *filepath) {
    return strncmp(BB_DIRNAME, filepath, 15) == 0;
}

// creacion de /fs.log siguiendo el patrón de fat_fuse_mknod
int bb_create_new_log_files(fat_volume vol) {

    bb_init_log_dir(vol);

    // busco el nodo del directorio padre
    fat_tree_node parent_node =
        fat_tree_node_search(vol->file_tree, BB_DIRNAME);
    if (parent_node == NULL) {
        fat_error("Parent directory not found");
        errno = ENOENT;
        return -errno;
    }

    fat_file parent = fat_tree_get_file(parent_node);
    if (!fat_file_is_directory(parent)) {
        fat_error("Parent is not a directory");
        errno = ENOTDIR;
        return -errno;
    }

    // creo el archivo con fat_file_init()
    // esto busca cluster libre, crea dentry y marca cluster como EOC
    fat_file log_file = fat_file_init(vol->table, false, BB_LOG_FILE);
    if (log_file == NULL) {
        fat_error("Failed to create log file");
        return -errno;
    }

    // inserto /fs.log en el árbol
    vol->file_tree = fat_tree_insert(vol->file_tree, parent_node, log_file);

    fat_file_dentry_add_child(parent, log_file);

    return 0;
}

u32 search_bb_orphan_dir_cluster(fat_volume vol) {
    const u32 MAX_SCAN = 10000;
    for (u32 c = 3; c < MAX_SCAN; ++c) {
        if (!fat_table_cluster_is_bad_sector(c))
            continue;
        if (bb_verify_orphan_directory(vol, c)) {
            return c;
        }
    }
    return 0;
}

bool bb_verify_orphan_directory(fat_volume vol, u32 cluster) {
    fat_file tmp_dir =
        fat_file_init_orphan_dir(".bb_orphan", vol->table, cluster);
    if (!tmp_dir)
        return false;

    GList *list = fat_file_read_children(tmp_dir);
    for (GList *aux = list; aux != NULL; aux = aux->next) {
        fat_dir_entry *entry = aux->data;

        if (bb_is_log_file_dentry(*entry)) {
            return true;
        }
    }
    fat_file_destroy(tmp_dir);

    return false;
}

int bb_create_orphan_directory(fat_volume vol, u32 *out_cluster) {
    //  Pedir un cluster libre
    u32 cluster = fat_table_get_next_free_cluster(vol->table);

    //  Marcarlo como "bad sector"
    fat_table_set_next_cluster(vol->table, cluster, FAT_CLUSTER_BAD_SECTOR);

    //  Escribir el directorio bb y el fs.log dentro de ese cluster
    bb_create_bb_directory_in_cluster(vol, cluster);

    *out_cluster = cluster;
    return 0;
}

int bb_create_bb_directory_in_cluster(fat_volume vol, u32 cluster) {

    // Construir el fat_file del directorio /bb con dentry fs.log
    fat_file bb_dir = fat_file_init_orphan_dir(BB_DIRNAME, vol->table, cluster);

    // Crear el archivo fs.log
    fat_file log_file = fat_file_init(vol->table, false, strdup("/fs.log"));

    // meter fs.log en bb
    fat_file_dentry_add_child(bb_dir, log_file);

    fat_file_destroy(bb_dir);
    return 0;
}

int bb_init_log_dir(fat_volume vol) {
    // Busco cluster huérfano
    u32 bb_cluster = search_bb_orphan_dir_cluster(vol);

    // si existe en el arbol no hago nada
    if (fat_tree_node_search(vol->file_tree, BB_DIRNAME)) {
        DEBUG("bb_init_log_dir(): /bb ya montado, no hago nada\n");
        return 0;
    }

    // Si no existe, crearlo
    if (!bb_cluster) {
        bb_create_orphan_directory(vol, &bb_cluster);
        DEBUG("directorio huerfano no encontrado, creandolo...\n");
    }

    // Integrar
    fat_tree_node root = fat_tree_node_search(vol->file_tree, "/");

    // fat file de /bb que APUNTA al cluster huérfano
    fat_file bb_dir =
        fat_file_init_orphan_dir(BB_DIRNAME, vol->table, bb_cluster);

    // Insertar /bb en el file_tree
    vol->file_tree = fat_tree_insert(vol->file_tree, root, bb_dir);

    fat_file_dentry_add_child(fat_tree_get_file(root), bb_dir);

    return 0;
}
