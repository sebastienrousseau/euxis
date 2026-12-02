import hashlib
import pickle


def digest(data):
    return hashlib.md5(data).hexdigest()


def load(blob):
    return pickle.loads(blob)
