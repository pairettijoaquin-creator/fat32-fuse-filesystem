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
    errno = 0;
    
    // verifico si ya existe log_file
    fat_file existing_log = fat_tree_search(vol->file_tree, "/fs.log");
    if (existing_log != NULL) {
        return 0;
    }
    
    // busco el nodo del directorio raíz (padre)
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
    
    // creo el archivo con fat_file_init()
    // esto busca cluster libre, crea dentry y marca cluster como EOC
    fat_file log_file = fat_file_init(vol->table, false, strdup("/fs.log"));
    if (log_file == NULL) {
        fat_error("Failed to create log file");
        return -errno;
    }
    
    // inserto /fs.log en el árbol
    vol->file_tree = fat_tree_insert(vol->file_tree, root_node, log_file); 
    
    fat_file_dentry_add_child(parent, log_file);

    return 0;
}