FROM python:3.11-slim
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY mock_replica.py .
ENTRYPOINT ["python3", "mock_replica.py"]
