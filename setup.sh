# NOTE: DO NOT DELETE OR MODIFY THIS SCRIPT. YOU ARE LIKELY LOOKING FOR PRETEST.SH

# add nonprivileged student user to disallow students from mucking with the autograder
# run all student code as user
# this assumes a debian-based linux image
adduser student --no-create-home --disabled-password -gecos ""

# put environments here
mkdir -p /galapagrader/environments/

# So that the student's program can access the files they need
# note that this means that all files *checking* the student's code must be separate from the directory
chown student /galapagrader/environments/
chmod u+rwx /galapagrader/environments/