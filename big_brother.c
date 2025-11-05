#include "big_brother.h"
#include "fat_volume.h"
#include "fat_table.h"
#include "fat_util.h"
#include <stdio.h>
#include <string.h>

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
int bb_create_log_files(fat_volume vol) {
    
    u32 value = bb_create_orphan_directory(vol);
    
    bb_init_log_dir(vol, value);
    
    // busco el nodo del directorio padre
    fat_tree_node parent_node = fat_tree_node_search(vol->file_tree, BB_DIRNAME);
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

 int bb_init_log_dir(fat_volume vol, u32 start_cluster){
    errno = 0;
    
    // verifico si ya existe el dir 
    fat_file existing_bb_dir = fat_tree_search(vol->file_tree, BB_DIRNAME);
    if (existing_bb_dir != NULL) {
        return 0;
    }

    // busco el nodo del directorio root (padre)
    fat_tree_node root_node = fat_tree_node_search(vol->file_tree, "/");
    if (root_node == NULL) {
        fat_error("Root directory not found");
        errno = ENOENT;
        return -errno;
    }

    fat_file parent = fat_tree_get_file(root_node);
    if (!fat_file_is_directory(parent)) {
        fat_error("Root is not a directory");
        errno = ENOTDIR;
        return -errno;
    }

    // creo el directorio
    fat_file bb_dir = fat_file_init(vol->table, true, BB_DIRNAME);
    if (bb_dir == NULL) {
        fat_error("Failed to create bb dir");
        return -errno;
    }

    vol->file_tree = fat_tree_insert(vol->file_tree, root_node, bb_dir); 
    
    fat_file_dentry_add_child(parent, bb_dir);

    return 0;
 }


 u32 bb_create_orphan_directory(fat_volume vol){
    fat_table table = vol->table;

    u32 cluster = fat_table_get_next_free_cluster(table);
    fat_table_set_next_cluster(table, cluster, FAT_CLUSTER_BAD_SECTOR);

    u32 value = fat_table_get_next_cluster(table, cluster);
    DEBUG("cluster: %u (0x%x)", cluster, value);

    if (value == FAT_CLUSTER_BAD_SECTOR) {
        DEBUG(" %u (0x%x) marcado como dañado", cluster, cluster);
    } else {
        DEBUG("no está dañado (cluster %u, valor leído = 0x%x)", cluster, value);
    }

    return value;
 }

u32 search_bb_orphan_dir_cluster(fat_volume vol) {
    for (u32 i = 0; i < 10000; i++) {
        if (fat_table_cluster_is_bad_sector(i))
            return i;
    }
    return 0; // No encontrado
}