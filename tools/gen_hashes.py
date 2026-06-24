import hashlib

def mk(pw, salt):
    h = hashlib.sha256((salt + pw).encode()).hexdigest()
    return f"$sha256${salt}${h}"

salts = {
    "admin": "a1b2c3d4e5f60718293a4b5c6d7e8f90",
    "ivan":  "b2c3d4e5f60718293a4b5c6d7e8f901a2",
    "maria": "c3d4e5f60718293a4b5c6d7e8f901a2b3",
}
print("admin123:", mk("admin123", salts["admin"]))
print("user123 ivan:", mk("user123", salts["ivan"]))
print("user123 maria:", mk("user123", salts["maria"]))
