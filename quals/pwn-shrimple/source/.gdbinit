tar rem :1235
# file vmlinux -o 0xf000000
add-symbol-file shrimpler.ko 0xffffffffc0400000
# kbase -r

define kload
	file vmlinux -o $arg0-0xffffffff81000000
end
